"""fleet_github: the shared GitHub CLI resolver and its per-attempt accounting.

Hermetic: every `gh` here is a stub in a temp dir (on native Windows, the
`gh.bat` + extensionless-Python twin lib_hermetic.sh describes), every event
root is a temp dir, and each test hands the resolver an explicit env dict, so
nothing reads the caller's PATH, ~/.fleet, or GitHub.
"""
import contextlib
import datetime as dt
import io
import json
import os
import subprocess
import sys
import tempfile
import unittest
import unittest.mock
from pathlib import Path

FLEET_DIR = Path(__file__).resolve().parent.parent
SUBJECT = FLEET_DIR / "fleet_github.py"
if not SUBJECT.is_file():
    print("SKIP: fleet_github.py absent", file=sys.stderr)
    sys.exit(3)
sys.path.insert(0, str(FLEET_DIR))
import fleet_github  # noqa: E402
from fleet_github_identity import user_environment  # noqa: E402

STUB_BODY = r'''
import json, os, sys
tag = os.path.basename(os.path.dirname(os.path.abspath(__file__)))
sys.stdout.buffer.write(("OUT %s " % tag).encode()
                        + json.dumps(sys.argv[1:]).encode() + b" \xc3\xa9\x00\n")
sys.stderr.buffer.write(b"ERR \xe2\x9c\x93\n")
sys.exit(int(os.environ.get("STUB_EXIT", "0")))
'''

# A pinned "real gh" that is itself a wrapper finding the launcher again.
LOOPBACK_BODY = r'''
import os, subprocess, sys
sys.exit(subprocess.run([sys.executable, os.environ["LAUNCH_SUBJECT"], "launch",
                         *sys.argv[1:]]).returncode)
'''

# A pinned "real gh" that reports which inherited tokens reached it.
TOKENS_BODY = r'''
import os, sys
print(" ".join("%s=%s" % (k, "set" if os.environ.get(k) else "-")
               for k in ("GH_TOKEN", "GITHUB_TOKEN")))
'''

SECRETS = ("secret-owner", "secret-repo", "4242", "TITLE-SECRET", "BODY-SECRET",
           "https://github.com/secret-owner/secret-repo/issues/4242", "ghp_TOKENSECRET")


# What gh sends to the GraphQL endpoint, and so to that quota.
GRAPHQL_SPELLINGS = ("graphql", "/graphql", "https://api.github.com/graphql",
                     "HTTPS://api.github.com/graphql?x=1", "https://ghe.example/api/graphql")
# gh takes the repository ahead of the verb, and ahead of the command too.
REST_LIST_FORMS = (["run", "-R", "o/r", "list"], ["workflow", "--repo=o/r", "list"],
                   ["cache", "ls"], ["run", "-Ro/r", "ls"], ["workflow", "--repo", "o/r", "ls"],
                   ["-R", "o/r", "run", "list"], ["run", "-L", "1", "list"])


def make_gh(directory, body=STUB_BODY):
    """An executable `gh` in `directory`; returns the path `shutil.which` finds."""
    d = Path(directory)
    d.mkdir(parents=True, exist_ok=True)
    script = d / "gh"
    # An absolute interpreter: tests narrow PATH to the stub dirs alone.
    shebang = "#!/usr/bin/env python3\n" if os.name == "nt" else f"#!{sys.executable}\n"
    script.write_text(shebang + body, encoding="utf-8", newline="\n")
    script.chmod(0o755)
    if os.name == "nt":
        bat = d / "gh.bat"
        bat.write_text('@"%s" "%%~dp0gh" %%*\r\n' % sys.executable, encoding="utf-8")
        return str(bat)
    return str(script)


def events_in(root):
    root = Path(root)
    if not root.is_dir():
        return []
    return sorted(p for p in root.rglob("*") if p.is_file())


def same_path(a, b):
    """Whether two paths are spelled alike. MSYS2 Python joins with `/` but
    lists a directory with a backslash, and Path's own `==` tells them apart."""
    return a.parts == b.parts


class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.real = make_gh(self.root / "real")
        self.stub = make_gh(self.root / "stub")
        self.launcher_dir = self.root / "launcher"
        self.launcher = make_gh(self.launcher_dir)
        self.events = self.root / "events"
        fleet_github._warned.clear()

    def tearDown(self):
        self.tmp.cleanup()

    def env(self, *path_dirs, accounting=True, **extra):
        env = {"PATH": os.pathsep.join(str(d) for d in path_dirs)}
        if accounting:
            env.update({
                "FLEET_GH_ACCOUNTING": "1", "FLEET_GH_REAL": self.real,
                "FLEET_GH_LAUNCHER": self.launcher, "FLEET_GH_EVENT_ROOT": str(self.events),
            })
        env.update(extra)
        return env


class RunEnvironment(unittest.TestCase):
    def test_child_receives_selected_identity_or_inherits_caller(self):
        with tempfile.TemporaryDirectory() as tmp, unittest.mock.patch.dict(os.environ, {
            "PATH": tmp,
            "FLEET_GH_IDENTITY": "app",
            "GH_TOKEN": "synthetic-app-token",
            "GITHUB_TOKEN": "synthetic-alternate-token",
        }):
            for key in fleet_github.ACCOUNTING_ENV:
                os.environ.pop(key, None)
            make_gh(tmp, """\
import json, os
import sys

if sys.argv[1:3] not in (["api", "user"], ["issue", "comment"]):
    sys.exit("unexpected gh command")
print(json.dumps([os.environ.get(key) for key in
                  ("FLEET_GH_IDENTITY", "GH_TOKEN", "GITHUB_TOKEN")]))
""")
            for args in (["api", "user"],
                         ["issue", "comment", "7", "--repo", "example/fake", "--body", "probe"]):
                for route, options, expected in (
                    ("user", {"env": user_environment()}, ["user", None, None]),
                    ("inherited", {}, ["app", "synthetic-app-token", "synthetic-alternate-token"]),
                ):
                    with self.subTest(command=args[:2], route=route):
                        proc = fleet_github.run(args, capture_output=True, text=True,
                                                timeout=10, **options)
                        self.assertEqual(proc.returncode, 0, proc.stderr)
                        self.assertEqual(json.loads(proc.stdout), expected)


class Classification(unittest.TestCase):
    CASES = [
        (["pr", "view", "1"], ("graphql", "read")),
        (["pr", "list", "--json", "number"], ("graphql", "read")),
        (["issue", "view", "7", "--comments"], ("graphql", "read")),
        (["pr", "diff", "3"], ("graphql", "read")),
        (["issue", "edit", "2", "--add-label", "x"], ("graphql", "write")),
        (["pr", "comment", "2", "--body", "x"], ("graphql", "write")),
        (["issue", "create", "--title", "t"], ("graphql", "write")),
        (["pr", "frobnicate"], ("other", "unknown")),
        (["api", "graphql", "-f", "query=query { viewer { login } }"], ("graphql_api", "read")),
        (["api", "graphql", "-f", "query=mutation { x }"], ("graphql_api", "write")),
        *((["api", endpoint, "-f", "query={rateLimit{cost}}"], ("graphql_api", "read"))
          for endpoint in GRAPHQL_SPELLINGS),
        (["api", "/graphql", "-f", "query=mutation { x }"], ("graphql_api", "write")),
        (["api", "repos/o/r/contents/graphql"], ("rest", "read")),
        (["api", "repos/o/r/pulls?per_page=100&page=2"], ("rest", "read")),
        (["api", "--paginate", "repos/o/r/issues"], ("rest", "read")),
        (["api", "-X", "PATCH", "repos/o/r/pulls/1", "--input", "-"], ("rest", "write")),
        (["api", "-XPATCH", "repos/o/r/pulls/1"], ("rest", "write")),
        (["-X", "PATCH", "api", "repos/o/r/pulls/1"], ("rest", "write")),
        (["api", "--method=DELETE", "repos/o/r/issues/1/labels/x"], ("rest", "write")),
        (["api", "repos/o/r/issues/1/labels", "-f", "labels[]=x"], ("rest", "write")),
        (["api", "-H", "Accept: x", "repos/o/r"], ("rest", "read")),
        (["api", "search/issues?q=test", "--paginate"], ("other", "unknown")),
        (["api", "/search/issues?q=test"], ("other", "unknown")),
        (["api", "https://api.github.com/search/code?q=x"], ("other", "unknown")),
        (["api", "repos/o/r/contents/search/x"], ("rest", "read")),
        (["search", "issues", "x"], ("other", "unknown")),
        (["run", "list"], ("rest", "read")),
        (["run", "view", "1", "--log"], ("rest", "read")),
        (["run", "rerun", "1"], ("rest", "write")),
        *((args, ("rest", "read")) for args in REST_LIST_FORMS),
        (["run", "-R", "o/r", "rerun", "1"], ("rest", "write")),
        (["workflow", "--repo", "o/r", "run", "x.yml"], ("rest", "write")),
        (["pr", "-R", "o/r", "ls"], ("graphql", "read")),
        (["issue", "--repo=o/r", "new", "--title", "t"], ("graphql", "write")),
        (["run", "-R", "list"], ("other", "unknown")),
        (["run", "-R", "o/r", "--", "list"], ("other", "unknown")),
        (["run", "frobnicate"], ("other", "unknown")),
        (["run"], ("other", "unknown")),
        (["workflow", "list"], ("rest", "read")),
        (["workflow", "run", "x.yml"], ("rest", "write")),
        (["cache", "list"], ("rest", "read")),
        (["cache", "delete", "1"], ("rest", "write")),
        (["auth", "token"], ("other", "unknown")),
        ([], ("other", "unknown")),
    ]

    def test_route_and_access(self):
        for args, want in self.CASES:
            with self.subTest(args=args):
                self.assertEqual(fleet_github.classify(args), want)

    def test_paging_mark(self):
        for args, want in (
            (["api", "repos/o/r/issues", "--paginate"], True),
            (["api", "--paginate=true", "repos/o/r/issues"], True),
            (["-X", "GET", "api", "repos/o/r/issues", "--paginate"], True),
            (["api", "--paginate=false", "repos/o/r/issues"], False),
            (["api", "repos/o/r/issues"], False),
            (["api", "repos/o/r/issues/1/comments", "-f", "--paginate"], False),
            (["pr", "list", "--paginate"], False),
            ([], False),
        ):
            with self.subTest(args=args):
                self.assertIs(fleet_github.paginates(args), want)

    def test_buckets_reconcile(self):
        seen = {fleet_github.bucket(*fleet_github.classify(a)) for a, _ in self.CASES}
        self.assertEqual(seen, set(fleet_github.BUCKETS))

    def test_refusal_then_rest_replay_is_two_attempts(self):
        rows = fleet_github.summarize([
            {"actor": "scout", **dict(zip(("route", "access"),
                                          fleet_github.classify(["issue", "view", "7"])))},
            {"actor": "scout", **dict(zip(("route", "access"),
                                          fleet_github.classify(["api", "repos/o/r/issues/7"])))},
        ])
        self.assertEqual(rows["scout"]["graphql_read"], 1)
        self.assertEqual(rows["scout"]["rest"], 1)
        self.assertEqual(rows["scout"]["total"], 2)


class Resolution(Base):
    def test_explicit_override_wins_and_is_never_counted(self):
        res = fleet_github.resolve("MY_GH_BIN", self.env(self.real_dir(), MY_GH_BIN=self.stub))
        self.assertFalse(res.accounted)
        self.assertEqual(Path(res.argv[-1]).stem, "gh")
        self.assertIn("stub", res.argv[-1])

    def real_dir(self):
        return Path(self.real).parent

    def test_path_prepended_stub_wins_uncounted(self):
        res = fleet_github.resolve(env=self.env(Path(self.stub).parent, self.real_dir()))
        self.assertFalse(res.accounted)
        self.assertIn("stub", res.argv[-1])

    def test_same_file_as_pinned_real_is_counted(self):
        res = fleet_github.resolve(env=self.env(self.real_dir()))
        self.assertTrue(res.accounted)
        self.assertIn("real", res.argv[-1])

    def test_launcher_first_is_counted_and_runs_the_pinned_real(self):
        res = fleet_github.resolve(env=self.env(self.launcher_dir, self.real_dir()))
        self.assertTrue(res.accounted)
        self.assertIn("real", res.argv[-1], "the pinned real runs, never the launcher itself")

    def test_python_path_starts_no_extra_interpreter(self):
        argv = fleet_github.argv(["pr", "view", "1"], env=self.env(self.real_dir()))
        if os.name == "nt":
            want = fleet_github._launch_argv(self.real)
            self.assertEqual(argv[:len(want)], want)
        else:
            # The marker tells the token shim (the POSIX pin) this call is
            # counted; `env` exec's gh in place, so it adds no interpreter.
            self.assertEqual(argv, ["/usr/bin/env", "FLEET_GH_LAUNCH_DEPTH=1", self.real,
                                    "pr", "view", "1"])
            self.assertNotIn(sys.executable, argv)

    def test_the_last_check_runs_with_only_the_launch_left(self):
        env, ran = self.env(self.real_dir()), []

        def launch(argv, **_kwargs):
            ran.append(argv[-3:])

        def check():
            self.assertEqual((len(events_in(self.events)), ran), (1, []))
            if stop:
                raise KeyError("stop")

        with unittest.mock.patch.object(fleet_github.subprocess, "run", launch):
            stop = True
            with self.assertRaises(KeyError):
                fleet_github.run(["pr", "merge", "1"], env=env, before_launch=check)
            self.assertEqual(ran, [])
            fleet_github.shutil.rmtree(self.events)
            stop = False
            fleet_github.run(["pr", "merge", "1"], env=env, before_launch=check)
            self.assertEqual(ran, [["pr", "merge", "1"]])
            with self.assertRaisesRegex(ValueError, "not one launch"):
                fleet_github.run(["pr", "comment", "1", "--body", "x"], env=env,
                                 before_launch=check)
            self.assertEqual(len(ran), 1)

    def test_uncounted_python_path_carries_no_marker(self):
        argv = fleet_github.argv(["pr", "view", "1"],
                                 env=self.env(Path(self.stub).parent, self.real_dir()))
        self.assertFalse(any(a.startswith("FLEET_GH_LAUNCH_DEPTH") for a in argv), argv)
        self.assertIn("stub", argv[-4], "the stub runs unchanged")

    def test_disabled_accounting_counts_nothing(self):
        res = fleet_github.resolve(env=self.env(self.real_dir(), accounting=False))
        self.assertFalse(res.accounted)

    def test_unreadable_pin_is_loud_not_silent(self):
        env = self.env(self.real_dir(), FLEET_GH_REAL=str(self.root / "gone" / "gh.exe"))
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            res = fleet_github.resolve(env=env)
        self.assertFalse(res.accounted)
        self.assertIn("cannot compare", err.getvalue())
        self.assertIn("uncounted", err.getvalue())

    def test_missing_gh_is_not_found(self):
        res = fleet_github.resolve(env=self.env(self.root / "empty"))
        self.assertFalse(res.found)

    def test_launcher_view_skips_itself_when_accounting_is_off(self):
        env = self.env(self.launcher_dir, self.real_dir(), accounting=False,
                       FLEET_GH_LAUNCHER=self.launcher)
        res = fleet_github.resolve(env=env, skip_launcher=True)
        self.assertFalse(res.accounted)
        self.assertIn("real", res.argv[-1], "a disabled launcher delegates past its own entry")


class Events(Base):
    def test_privacy_only_metadata_is_written(self):
        args = ["issue", "create", "--repo", "secret-owner/secret-repo", "--title", "TITLE-SECRET",
                "--body", "BODY-SECRET https://github.com/secret-owner/secret-repo/issues/4242",
                "--token", "ghp_TOKENSECRET"]
        path = fleet_github.record(args, self.env(FLEET_ROLE="worker", FLEET_RUNTIME="claude"))
        text = Path(path).read_text(encoding="utf-8")
        for secret in SECRETS:
            self.assertNotIn(secret, text)
        event = json.loads(text)
        self.assertEqual(set(event), {"ts", "actor", "runtime", "route", "access",
                                      "identity", "agent", "paginated"})
        self.assertEqual((event["actor"], event["runtime"], event["route"], event["access"]),
                         ("worker", "claude", "graphql", "write"))

    def test_actor_precedence(self):
        cases = [({"FLEET_GH_ACTOR": "scout", "FLEET_ROLE": "worker"}, "scout"),
                 ({"FLEET_ROLE": "opus-reviewer"}, "opus-reviewer"), ({}, "unknown")]
        for extra, want in cases:
            with self.subTest(want=want):
                self.assertEqual(fleet_github.actor_of(extra), want)

    def test_who_ran_it_and_on_whose_quota(self):
        app = {"GH_TOKEN": "ghs_SYNTHETIC"}
        pane = {**app, "FLEET_GH_IDENTITY": "user", "FLEET_ROLE": "worker",
                "FLEET_ASSIGNED_WORKTREE": "/clone/.claude/worktrees/pool-3/"}
        scout = {**app, "FLEET_GH_ACTOR": "scout"}
        for name, env, want in (
            ("pane", pane, ("worker", "user", "pool-3")),
            ("daemon", scout, ("scout", "app", "none")),
            ("the scout's probe of the pane quota", user_environment(scout),
             ("scout", "user", "none")),
            ("human shell", {}, ("unknown", "user", "none")),
        ):
            with self.subTest(name):
                path = fleet_github.record(["api", "repos/o/r"], self.env(**env))
                event = json.loads(Path(path).read_text(encoding="utf-8"))
                self.assertEqual((event["actor"], event["identity"], event["agent"]), want)
                self.assertIs(event["paginated"], False)

    def test_concurrent_writers_never_share_or_tear_a_file(self):
        code = ("import sys; sys.path.insert(0, sys.argv[1]); import fleet_github as g\n"
                "for _ in range(40): g.record(['pr', 'view', '1'], "
                "{'FLEET_GH_EVENT_ROOT': sys.argv[2], 'FLEET_ROLE': sys.argv[3]})\n")
        actors = ("worker", "sonnet-reviewer", "opus-reviewer", "unknown-ish", "architect")
        procs = [subprocess.Popen([sys.executable, "-c", code, str(FLEET_DIR), str(self.events), a])
                 for a in actors]
        for p in procs:
            self.assertEqual(p.wait(timeout=120), 0)
        files = events_in(self.events)
        self.assertEqual(len(files), 200)
        self.assertFalse([f for f in files if f.name.startswith(".")], "no temp file left behind")
        counts = {}
        for f in files:
            actor = json.loads(f.read_text(encoding="utf-8"))["actor"]
            counts[actor] = counts.get(actor, 0) + 1
        self.assertEqual(counts, dict.fromkeys(actors, 40))

    def test_reader_skips_temp_torn_and_foreign_files(self):
        now = 1790000000.0
        fleet_github.record(["pr", "view", "1"], self.env(FLEET_ROLE="worker"), now=now)
        hour = next(p for p in self.events.iterdir())
        (hour / ".x.json.tmp").write_text('{"ts": "2026-09-21T14:13:20Z"}', encoding="utf-8")
        (hour / "torn.json").write_text('{"ts": "2026-09-21T14:1', encoding="utf-8")
        (hour / "notes.txt").write_text("x", encoding="utf-8")
        since = dt.datetime.fromtimestamp(now - 60, dt.timezone.utc)
        until = dt.datetime.fromtimestamp(now + 60, dt.timezone.utc)
        got = list(fleet_github.iter_events(self.events, since, until))
        self.assertEqual(len(got), 1)
        self.assertEqual(got[0]["actor"], "worker")

    def test_reader_survives_a_shard_pruned_after_discovery(self):
        import shutil
        from unittest import mock
        now = 1790000000.0
        # Newest first keeps both fixtures alive even when every write prunes.
        with mock.patch.object(fleet_github.random, "randrange", return_value=0):
            for hours_ago in (0, 72):
                fleet_github.record(["pr", "view", "1"], self.env(FLEET_ROLE="worker"),
                                    now=now - hours_ago * 3600)
        self.assertEqual(len(list(self.events.iterdir())), 2)
        old = min(p for p in self.events.iterdir())
        real_iterdir = Path.iterdir

        def prune_then_list(path):
            # A concurrent writer's prune() lands between iter_events' listing of
            # the root and its listing of this shard.
            if path == old:
                shutil.rmtree(path)
            return real_iterdir(path)

        since = dt.datetime.fromtimestamp(now - 100 * 3600, dt.timezone.utc)
        until = dt.datetime.fromtimestamp(now + 60, dt.timezone.utc)
        with mock.patch.object(Path, "iterdir", autospec=True, side_effect=prune_then_list):
            got = list(fleet_github.iter_events(self.events, since, until))
        self.assertFalse(old.exists())
        self.assertEqual(len(got), 1)

    def test_retention_prunes_only_closed_old_hours(self):
        now = 1790000000.0
        for hours_ago in (0, 47, 49, 72):
            fleet_github.record(["pr", "view", "1"], self.env(), now=now - hours_ago * 3600)
        (self.events / "not-an-hour").mkdir()
        removed = fleet_github.prune(self.events, now=now, retention_hours=48)
        self.assertEqual(len(removed), 2)
        left = {p.name for p in self.events.iterdir()}
        self.assertIn("not-an-hour", left)
        self.assertEqual(len(events_in(self.events)), 2)

    def test_unwritable_root_warns_and_never_raises(self):
        blocker = self.root / "file-not-dir"
        blocker.write_text("x", encoding="utf-8")
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            self.assertIsNone(fleet_github.record(["pr", "view", "1"],
                                                  {"FLEET_GH_EVENT_ROOT": str(blocker / "sub")}))
        self.assertIn("cannot write an accounting event", err.getvalue())


class CoreWindow(Base):
    """What `attempts` says of one core quota sample."""

    RESET = 1790000000
    OBSERVED = RESET - 600

    def setUp(self):
        super().setUp()
        self.events.mkdir()
        # A write's own prune would take the hours a fixture is about to read.
        patcher = unittest.mock.patch.object(fleet_github.random, "randrange", return_value=1)
        patcher.start()
        self.addCleanup(patcher.stop)

    def sample(self, **fields):
        return {"identity": "user", "rateLimitType": "github_core", "limit": 5000,
                "remaining": 400, "resetsAt": self.RESET, "observed_at": self.OBSERVED, **fields}

    def add(self, *args, ago=60, **env):
        env = {"FLEET_GH_IDENTITY": "user", "FLEET_ROLE": "worker",
               "FLEET_ASSIGNED_WORKTREE": "/clone/pool-3", **env}
        return Path(fleet_github.record(args or ("api", "repos/o/r"), self.env(**env),
                                        now=self.OBSERVED - ago))

    def say(self, **fields):
        return fleet_github.describe_core_window(self.sample(**fields), str(self.events))

    def test_both_numbers_in_their_own_units(self):
        for _ in range(3):
            self.add()
        self.add("api", "repos/o/r/issues", "--paginate", FLEET_ASSIGNED_WORKTREE="/clone/pool-1")
        self.assertEqual(
            self.say(),
            "2026-09-21T13:13:20Z to 2026-09-21T14:03:20Z: the limiter counted 4600 of 5000 "
            "requests; this host recorded 4 gh command attempts (one attempt can be zero, one or "
            "many requests), 1 of them paging, most from worktree pool-3 (3)")

    def test_an_actor_stands_in_where_there_is_no_worktree(self):
        self.add(FLEET_ASSIGNED_WORKTREE="", FLEET_GH_ACTOR="scout")
        self.assertIn("most from actor scout (1)", self.say())

    def test_other_identities_pools_and_windows_are_not_counted(self):
        self.add()
        self.add(FLEET_GH_IDENTITY="app", GH_TOKEN="ghs_SYNTHETIC")
        self.add("pr", "view", "1")
        self.add("api", "graphql", "-f", "query={x}")
        self.add(ago=3600)
        self.add(ago=-1)
        text = self.say()
        self.assertIn("recorded 1 gh command attempts", text)
        self.assertNotIn("no identity", text)
        self.assertIn("recorded 1 gh command attempts", self.say(identity="app"))

    def test_a_search_is_in_no_part_of_the_core_count(self):
        self.add("api", "repos/o/r/issues", "--paginate", FLEET_ASSIGNED_WORKTREE="/clone/pool-1")
        for endpoint in ("search/issues?q=QUERY-SECRET", "/search/issues?q=QUERY-SECRET"):
            for _ in range(2):
                text = self.add("api", endpoint, "--paginate").read_text(encoding="utf-8")
                self.assertNotIn("search", text)
                self.assertNotIn("SECRET", text)
        self.assertIn("recorded 1 gh command attempts (one attempt can be zero, one or many "
                      "requests), 1 of them paging, most from worktree pool-1 (1)", self.say())

    def test_every_spelling_lands_in_its_own_pool(self):
        self.add(FLEET_ASSIGNED_WORKTREE="/clone/pool-1")
        for endpoint in GRAPHQL_SPELLINGS:
            self.add("api", endpoint, "--paginate", "-f", "query={rateLimit{cost}}",
                     FLEET_ASSIGNED_WORKTREE="/clone/pool-2")
        for args in REST_LIST_FORMS[:3]:
            self.add(*args)
        self.assertIn("recorded 4 gh command attempts (one attempt can be zero, one or many "
                      "requests), 0 of them paging, most from worktree pool-3 (3)", self.say())

    def test_events_with_no_identity_are_named_apart(self):
        self.add()
        for _ in range(2):
            path = self.add()
            event = json.loads(path.read_text(encoding="utf-8"))
            old = {key: event[key] for key in ("ts", "actor", "runtime", "route", "access")}
            path.write_text(json.dumps(old), encoding="utf-8")
        text = self.say()
        self.assertIn("recorded 1 gh command attempts", text)
        self.assertTrue(text.endswith("; 2 more carry no identity"), text)

    def test_unreadable_files_are_skipped_and_the_rest_counted(self):
        path = self.add()
        whole = path.read_text(encoding="utf-8")
        (path.parent / ".hidden.json").write_text(whole, encoding="utf-8")
        (path.parent / "torn.json").write_text(whole[:-20], encoding="utf-8")
        self.assertIn("recorded 1 gh command attempts", self.say())

    def test_an_hour_pruned_during_the_read_is_skipped(self):
        self.add()
        gone = self.add(ago=2999).parent
        self.assertEqual(len(list(self.events.iterdir())), 2)
        real_iterdir = Path.iterdir

        def prune_then_list(path):
            if same_path(path, gone):
                fleet_github.shutil.rmtree(path)
            return real_iterdir(path)

        with unittest.mock.patch.object(Path, "iterdir", autospec=True,
                                        side_effect=prune_then_list):
            self.assertIn("recorded 1 gh command attempts", self.say())

    def test_no_accounting_differs_from_a_count_of_zero(self):
        self.assertIn("recorded 0 gh command attempts", self.say())
        for root in (str(self.root / "absent"), None):
            with self.subTest(root=root):
                text = fleet_github.describe_core_window(self.sample(), root)
                self.assertIn("4600 of 5000 requests; this host has no gh accounting", text)
                self.assertNotIn("recorded", text)

    def test_a_failed_read_is_never_a_count(self):
        path = self.add()
        self.add(ago=2999)

        def refuse(name, target, error):
            real = getattr(Path, name)

            def call(this, *args, **kwargs):
                if same_path(this, target):
                    raise error(13, "refused")
                return real(this, *args, **kwargs)
            return unittest.mock.patch.object(Path, name, autospec=True, side_effect=call)

        for name, target in (("iterdir", self.events), ("iterdir", path.parent),
                             ("read_text", path)):
            with self.subTest(target=target), refuse(name, target, PermissionError):
                text = self.say()
                self.assertIn("counted 4600 of 5000 requests; the gh command attempts are "
                              "unavailable (unreadable accounting: refused)", text)
                self.assertNotIn("recorded", text)
                since, until = (dt.datetime.fromtimestamp(t, dt.timezone.utc)
                                for t in (self.RESET - 3600, self.RESET))
                self.assertEqual(len(list(fleet_github.iter_events(self.events, since, until))),
                                 0 if target == self.events else 1, "other readers go on")
        with refuse("read_text", path, FileNotFoundError):
            self.assertIn("recorded 1 gh command attempts", self.say(), "a file that is gone")

    def test_a_sample_without_a_usable_reset_gives_no_attempts(self):
        self.add()
        for reset in (None, "soon", float("inf"), self.OBSERVED + 3600):
            with self.subTest(reset=reset):
                text = self.say(resetsAt=reset)
                self.assertIn("counted 4600 of 5000 requests", text)
                self.assertIn("attempts are unavailable", text)

    def test_a_sample_without_a_limit_or_remainder_still_gives_attempts(self):
        self.add()
        for field in ("limit", "remaining"):
            with self.subTest(field=field):
                text = self.say(**{field: None})
                self.assertIn("the limiter's request count is unavailable", text)
                self.assertIn("recorded 1 gh command attempts", text)

    def test_an_iso_reset_reads_like_an_epoch(self):
        self.add()
        iso = dt.datetime.fromtimestamp(self.RESET, dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
        self.assertEqual(self.say(resetsAt=iso), self.say())

    def test_the_command(self):
        self.add()

        def run(*args):
            return subprocess.run([sys.executable, str(SUBJECT), "attempts", *args],
                                  env={**os.environ, "FLEET_GH_EVENT_ROOT": str(self.events)},
                                  capture_output=True, text=True, timeout=60)

        self.assertEqual(run(json.dumps(self.sample())).stdout.strip(), self.say())
        for bad in ("", "{", "[]", "{}", json.dumps(self.sample(rateLimitType="github_graphql"))):
            with self.subTest(sample=bad):
                self.assertEqual(run(bad).stdout.strip(),
                                 "the reading that closed the gate is unavailable")
        self.assertEqual(run().returncode, 2)


class Launcher(Base):
    """`fleet_github.py launch`: the shell launcher's core, as a child process."""

    def launch(self, env, *args, stub_exit="0"):
        full = {**os.environ, **env, "STUB_EXIT": stub_exit}
        for key in fleet_github.ACCOUNTING_ENV:
            if key not in env:
                full.pop(key, None)
        return subprocess.run([sys.executable, str(SUBJECT), "launch", *args], env=full,
                              capture_output=True, timeout=60)

    def direct(self, gh, *args, stub_exit="0"):
        return subprocess.run([*fleet_github._launch_argv(gh), *args],
                              env={**os.environ, "STUB_EXIT": stub_exit},
                              capture_output=True, timeout=60)

    def test_counted_launch_is_byte_transparent(self):
        args = ("api", "repos/o/r/pulls?per_page=100&page=2")
        got = self.launch(self.env(self.real_dir()), *args, stub_exit="7")
        want = self.direct(self.real, *args, stub_exit="7")
        self.assertEqual(got.returncode, 7)
        self.assertEqual(got.stdout, want.stdout)
        self.assertEqual(got.stderr, want.stderr)
        self.assertIn(b'"repos/o/r/pulls?per_page=100&page=2"', got.stdout)
        self.assertEqual(len(events_in(self.events)), 1)

    def real_dir(self):
        return Path(self.real).parent

    def test_stub_first_runs_the_stub_and_writes_nothing(self):
        got = self.launch(self.env(Path(self.stub).parent, self.real_dir()), "pr", "view", "1")
        self.assertEqual(got.returncode, 0)
        self.assertTrue(got.stdout.startswith(b"OUT stub "), got.stdout)
        self.assertEqual(events_in(self.events), [])

    def test_missing_gh_exits_127(self):
        got = self.launch(self.env(self.root / "empty"), "pr", "view", "1")
        self.assertEqual(got.returncode, 127)
        self.assertIn(b"gh: command not found", got.stderr)

    def test_pinned_gh_leading_back_to_the_launcher_is_refused_not_looped(self):
        loop = make_gh(self.root / "loop", LOOPBACK_BODY)
        env = self.env(Path(loop).parent, FLEET_GH_REAL=loop, LAUNCH_SUBJECT=str(SUBJECT))
        got = self.launch(env, "pr", "view", "1")
        self.assertEqual(got.returncode, 126)
        self.assertIn(b"refusing to loop", got.stderr)
        self.assertIn(os.fsencode(loop), got.stderr, "the refusal names the pinned gh")
        self.assertEqual(len(events_in(self.events)), fleet_github.MAX_LAUNCH_DEPTH,
                         "one event per pass, then none")

    def test_call_at_the_cap_runs_nothing_and_counts_nothing(self):
        env = self.env(self.real_dir(), FLEET_GH_LAUNCH_DEPTH=str(fleet_github.MAX_LAUNCH_DEPTH))
        got = self.launch(env, "pr", "view", "1")
        self.assertEqual(got.returncode, 126)
        self.assertEqual(got.stdout, b"")
        self.assertEqual(events_in(self.events), [])

    def test_nested_call_below_the_cap_still_runs_and_is_counted(self):
        env = self.env(self.real_dir(),
                       FLEET_GH_LAUNCH_DEPTH=str(fleet_github.MAX_LAUNCH_DEPTH - 1))
        got = self.launch(env, "pr", "view", "1")
        self.assertEqual(got.returncode, 0)
        self.assertTrue(got.stdout.startswith(b"OUT real "), got.stdout)
        self.assertEqual(len(events_in(self.events)), 1)

    def test_user_identity_reaches_gh_without_inherited_tokens(self):
        # On native Windows the pin is gh.exe itself, so the token shim's
        # user-identity arm never runs for a pane's shell call; launch owns it.
        real = make_gh(self.root / "tokens", TOKENS_BODY)
        tokens = {"GH_TOKEN": "ghs_INHERITED", "GITHUB_TOKEN": "ghp_INHERITED"}
        user = self.launch(self.env(Path(real).parent, FLEET_GH_REAL=real,
                                    FLEET_GH_IDENTITY="user", **tokens), "pr", "view", "1")
        self.assertEqual(user.stdout.strip(), b"GH_TOKEN=- GITHUB_TOKEN=-")
        app = self.launch(self.env(Path(real).parent, FLEET_GH_REAL=real,
                                   FLEET_GH_IDENTITY="app", **tokens), "pr", "view", "1")
        self.assertEqual(app.stdout.strip(), b"GH_TOKEN=set GITHUB_TOKEN=set")
        self.assertEqual(len(events_in(self.events)), 2, "both calls are counted")

    def test_unreadable_depth_is_a_first_pass(self):
        for raw in ("", "garbage", "-3"):
            self.assertEqual(fleet_github._launch_depth({"FLEET_GH_LAUNCH_DEPTH": raw}), 0, raw)
        self.assertEqual(fleet_github._launch_depth({}), 0)
        self.assertEqual(fleet_github._launch_depth({"FLEET_GH_LAUNCH_DEPTH": "5"}), 5)


class LoadPages(unittest.TestCase):
    def test_merged_and_separate_array_pages_read_the_same(self):
        for text in ('[{"id": 1}, {"id": 2}]', '[{"id": 1}][{"id": 2}]',
                     '[{"id": 1}]\n[{"id": 2}]\r\n', '[{"id": 1}]\n[]\n[{"id": 2}]'):
            self.assertEqual(fleet_github.load_pages(text), [{"id": 1}, {"id": 2}], text)

    def test_a_lone_document_is_returned_as_it_is(self):
        self.assertEqual(fleet_github.load_pages('{"id": 1}\n'), {"id": 1})
        self.assertEqual(fleet_github.load_pages("[]"), [])

    def test_anything_else_is_refused(self):
        for text in ("", " \n", "[1][2", "[1] oops", '{"id": 1}{"id": 2}', '[1]{"id": 2}'):
            with self.assertRaises(ValueError, msg=text):
                fleet_github.load_pages(text)

    def test_the_reader_tells_a_failed_read_from_an_empty_list(self):
        def read(returncode, stdout):
            done = subprocess.CompletedProcess([], returncode, stdout=stdout, stderr="")
            with unittest.mock.patch.object(fleet_github, "run", return_value=done) as run:
                rows = fleet_github.rest_reader("o/r")("issues?state=open")
            self.assertEqual(run.call_args.args[0],
                             ["api", "repos/o/r/issues?state=open", "--paginate"])
            return rows

        self.assertEqual(read(0, "[]"), [])
        self.assertEqual(read(0, '[{"id": 1}][{"id": 2}]'), [{"id": 1}, {"id": 2}])
        self.assertIsNone(read(1, "[]"))
        self.assertIsNone(read(0, "not json"))


if __name__ == "__main__":
    unittest.main()
