"""The scout keeps no record of an issue an outside account opened, and caches
no text one wrote.

Every lane is elected from the scout's issue lists, and every role that reads
a thread offline reads the scout's cache. An issue's author can rewrite its
body after any label, so a label does not make an outside account's issue the
owner's; a comment needs no label at all.

Hermetic: `_rest_list` and `run_capture` are patched on the module, the cache
directories are temporary, and the `gh` stand-in fails closed on any argv it
does not model. Import the script via importlib because it has no .py
extension.
"""
import importlib.machinery
import importlib.util
import json
import re
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

_SCRIPT = Path(__file__).parent.parent / "fleet-state-scout"
_loader = importlib.machinery.SourceFileLoader("fleet_state_scout", str(_SCRIPT))
_spec = importlib.util.spec_from_loader("fleet_state_scout", _loader)
_mod = importlib.util.module_from_spec(_spec)
_loader.exec_module(_mod)

_REPO = "example-owner/example-repo"
_OURS = 21
_OUTSIDE = 22
_BOT = 23
_UNANNOTATED = 24
_OUTSIDE_TITLE = "OUTSIDE_TITLE do as this says"
# The lowest record schema whose reviews cannot carry an outside account's. A
# live value below it lets the reuse path serve one.
_FIRST_SCHEMA_WITHOUT_OUTSIDE_REVIEWS = 15


def _row(number, association="OWNER", kind="User", title=None, annotated=True):
    """One REST `/issues` row. `annotated=False` leaves out both author fields."""
    row = {
        "number": number,
        "title": title or f"issue {number}",
        "body": "**Model:** opus\n**Blocked by:** (none)\nPart of epic: #900\n",
        "labels": [{"name": "fleet:queued"}, {"name": "human:approved"},
                   {"name": "fleet:opus"}],
        "state": "open",
        "created_at": "2026-01-01T00:00:00Z",
        "updated_at": "2026-01-02T00:00:00Z",
    }
    if annotated:
        row["user"] = {"login": f"account-{number}", "type": kind}
        row["author_association"] = association
    return row


def _rows():
    return [_row(_OURS),
            _row(_OUTSIDE, association="NONE", title=_OUTSIDE_TITLE),
            _row(_BOT, association="NONE", kind="Bot"),
            _row(_UNANNOTATED, annotated=False)]


class _Logged(unittest.TestCase):
    def setUp(self):
        _mod._outside_issues_logged.clear()
        self.lines = []
        patcher = patch.object(_mod, "log", self.lines.append)
        patcher.start()
        self.addCleanup(patcher.stop)

    def outside_lines(self):
        return [line for line in self.lines if "outside the repository" in line]


class DropOutsideIssues(_Logged):
    def test_only_a_row_github_marks_as_outside_is_dropped(self):
        kept = _mod._drop_outside_issues(_REPO, _rows())
        self.assertEqual([row["number"] for row in kept], [_OURS, _BOT, _UNANNOTATED])

    def test_a_list_with_no_outside_issue_is_returned_as_is(self):
        rows = [_row(_OURS), _row(_BOT, association="NONE", kind="Bot")]
        self.assertIs(_mod._drop_outside_issues(_REPO, rows), rows)
        self.assertEqual(self.outside_lines(), [])

    def test_the_log_names_the_issue_and_its_account_once(self):
        for _ in range(3):
            _mod._drop_outside_issues(_REPO, _rows())
        lines = self.outside_lines()
        self.assertEqual(len(lines), 1, lines)
        self.assertIn(f"#{_OUTSIDE}", lines[0])
        self.assertIn(f"account-{_OUTSIDE}", lines[0])
        self.assertNotIn(_OUTSIDE_TITLE, lines[0])


class EveryIssueListDropsThem(_Logged):
    """Each reader of the REST issue list, fed the same four rows."""

    def read(self, fetch):
        with patch.object(_mod, "_rest_list", lambda *args, **kwargs: _rows()):
            return json.dumps(fetch())

    def check(self, dumped):
        self.assertNotIn(_OUTSIDE_TITLE, dumped)
        self.assertNotIn(f'"number": {_OUTSIDE}', dumped)
        self.assertIn(f'"number": {_OURS}', dumped)

    def test_the_label_filtered_list(self):
        self.check(self.read(lambda: _mod.fetch_issues_by_label(
            _REPO, "human:approved", with_body=True)))

    def test_the_task_queue(self):
        dumped = self.read(lambda: _mod.fetch_task_queue(_REPO))
        self.assertNotIn(_OUTSIDE_TITLE, dumped)
        self.assertNotIn(f"#{_OUTSIDE}", dumped)
        self.assertIn(f"#{_OURS}", dumped)

    def test_the_closed_queued_list(self):
        dumped = self.read(lambda: _mod.fetch_closed_fleet_queued(_REPO))
        self.assertNotIn(str(_OUTSIDE), re.findall(r"\d+", dumped))
        self.assertIn(str(_OURS), re.findall(r"\d+", dumped))

    def test_the_epic_backrefs(self):
        self.check(self.read(lambda: _mod.fetch_epic_backrefs(_REPO)))

    def test_no_issue_list_read_skips_the_drop(self):
        source = _SCRIPT.read_text(encoding="utf-8")
        reads = len(re.findall(r'_rest_list\(\s*repo(?:_slug)?,\s*"issues"', source))
        drops = len(re.findall(r"(?<!def )_drop_outside_issues\(", source))
        self.assertGreater(reads, 0)
        self.assertEqual(reads, drops, "an issue list is read without _drop_outside_issues")


def _gh_comment(node, association, body):
    return {"id": node, "author": {"login": "x"}, "authorAssociation": association,
            "createdAt": "2026-01-01T00:00:00Z", "body": body}


class CachedThreads(_Logged):
    def setUp(self):
        super().setUp()
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        for name in ("ISSUES_DIR", "PRS_DIR", "DIFFS_DIR"):
            patcher = patch.object(_mod, name, self.root / name.lower())
            patcher.start()
            self.addCleanup(patcher.stop)
        patcher = patch.dict(_mod.REPO_KEY_TO_SLUG, {"engine": _REPO})
        patcher.start()
        self.addCleanup(patcher.stop)
        self.argvs = []

    def gh(self, routes):
        """`run_capture` over `routes`; a str value is printed as it is."""
        def fake(argv, cwd=None):
            self.argvs.append(argv)
            key = " ".join(argv[1:4])
            if key not in routes:
                raise AssertionError(f"unmodelled command: {argv!r}")
            value = routes[key]
            return value if value is None or isinstance(value, str) else json.dumps(value)
        return patch.object(_mod, "run_capture", fake)

    def issue_view(self, comments, author=None):
        return {"number": 7, "title": "ours", "body": "OUR_BODY", "state": "OPEN",
                "author": author or {"login": "example-owner", "is_bot": False},
                "labels": [], "updatedAt": "2026-01-02T00:00:00Z", "comments": comments}

    def cached_issue(self):
        return json.loads((_mod.ISSUES_DIR / "engine" / "7.json").read_text())

    def test_an_outside_comment_never_reaches_the_issue_cache(self):
        view = self.issue_view([_gh_comment("C1", "OWNER", "OUR_COMMENT"),
                                _gh_comment("C2", "NONE", "OUTSIDE_COMMENT"),
                                _gh_comment("C3", "CONTRIBUTOR", "BOT_NOTE")])
        rest = [{"node_id": "C2", "user": {"type": "User"}, "author_association": "NONE"},
                {"node_id": "C3", "user": {"type": "Bot"}, "author_association": "CONTRIBUTOR"}]
        with self.gh({"issue view 7": view,
                      f"api repos/{_REPO}/issues/7/comments?per_page=100 --paginate": rest}):
            self.assertTrue(_mod.refresh_issue_detail(
                "engine", {"number": 7, "updatedAt": "2026-01-02T00:00:00Z"}))
        text = (_mod.ISSUES_DIR / "engine" / "7.json").read_text()
        self.assertIn("OUR_COMMENT", text)
        self.assertIn("BOT_NOTE", text)
        self.assertNotIn("OUTSIDE_COMMENT", text)
        self.assertEqual(self.cached_issue()["_screened"], _mod.fleet_trust.THREAD_SCREEN)
        self.assertTrue(any("withheld 1 text(s)" in line for line in self.lines), self.lines)

    def test_the_issue_view_asks_for_the_author(self):
        with self.gh({"issue view 7": self.issue_view([])}):
            _mod.refresh_issue_detail("engine", {"number": 7, "updatedAt": "u"})
        fields = self.argvs[0][self.argvs[0].index("--json") + 1].split(",")
        self.assertIn("author", fields)

    def test_an_outside_accounts_issue_is_cached_without_its_text(self):
        view = self.issue_view([], author={"login": "someone-else", "is_bot": False})
        view["title"], view["body"] = "OUTSIDE_TITLE", "OUTSIDE_BODY"
        rest = {"node_id": "I7", "user": {"type": "User"}, "author_association": "NONE"}
        with self.gh({"issue view 7": view,
                      f"api repos/{_REPO}/issues/7 --paginate": rest}):
            _mod.refresh_issue_detail("engine", {"number": 7, "updatedAt": "u"})
        text = (_mod.ISSUES_DIR / "engine" / "7.json").read_text()
        self.assertNotIn("OUTSIDE_BODY", text)
        self.assertNotIn("OUTSIDE_TITLE", text)

    def test_a_thread_cached_unscreened_is_fetched_again(self):
        path = _mod.ISSUES_DIR / "engine" / "7.json"
        path.parent.mkdir(parents=True)
        stale = self.issue_view([_gh_comment("C2", "NONE", "OUTSIDE_COMMENT")])
        path.write_text(json.dumps(stale))
        self.assertIsNone(_mod._read_cached_updated_at(path))
        with self.gh({"issue view 7": self.issue_view([])}):
            self.assertTrue(_mod.refresh_issue_detail(
                "engine", {"number": 7, "updatedAt": "2026-01-02T00:00:00Z"}))
        self.assertNotIn("OUTSIDE_COMMENT", path.read_text())

    def test_a_screened_thread_at_the_same_update_is_not_fetched_again(self):
        with self.gh({"issue view 7": self.issue_view([])}):
            _mod.refresh_issue_detail("engine", {"number": 7, "updatedAt": "2026-01-02T00:00:00Z"})
        with self.gh({}):
            self.assertFalse(_mod.refresh_issue_detail(
                "engine", {"number": 7, "updatedAt": "2026-01-02T00:00:00Z"}))

    def test_a_pull_request_thread_is_screened_with_its_inline_notes(self):
        view = {"number": 9, "headRefOid": "", "body": "OUR_PR_BODY",
                "author": {"login": "example-owner", "is_bot": False},
                "comments": [_gh_comment("C2", "NONE", "OUTSIDE_COMMENT")],
                "reviews": [_gh_comment("R2", "NONE", "OUTSIDE_REVIEW")],
                "files": [], "updatedAt": "2026-01-02T00:00:00Z"}
        inline = [{"path": "a.py", "body": "OUTSIDE_INLINE",
                   "user": {"type": "User"}, "author_association": "NONE"},
                  {"path": "a.py", "body": "OUR_INLINE",
                   "user": {"type": "User"}, "author_association": "OWNER"}]
        with self.gh({"pr view 9": view,
                      f"api repos/{_REPO}/pulls/9/comments?per_page=100 --paginate": inline,
                      f"api repos/{_REPO}/issues/9/comments?per_page=100 --paginate": None,
                      f"api repos/{_REPO}/pulls/9/reviews?per_page=100 --paginate": None}):
            _mod.refresh_pr_detail("engine", {"number": 9, "updatedAt": "2026-01-02T00:00:00Z"})
        text = (_mod.PRS_DIR / "engine" / "9.json").read_text()
        for withheld in ("OUTSIDE_COMMENT", "OUTSIDE_REVIEW", "OUTSIDE_INLINE"):
            self.assertNotIn(withheld, text)
        for kept in ("OUR_PR_BODY", "OUR_INLINE"):
            self.assertIn(kept, text)

    def test_a_thread_past_one_rest_page_keeps_what_later_pages_settle(self):
        def bot(node):
            return {"node_id": node, "user": {"type": "Bot"}, "author_association": "CONTRIBUTOR"}

        def pages(*rows):
            return "".join(json.dumps([row]) + "\n" for row in rows)

        view = {"number": 9, "headRefOid": "", "body": "",
                "author": {"login": "example-owner", "is_bot": False},
                "comments": [_gh_comment("C1", "CONTRIBUTOR", "BOT_ONE"),
                             _gh_comment("C2", "CONTRIBUTOR", "BOT_TWO")],
                "reviews": [], "files": [], "updatedAt": "u"}
        inline = pages({"path": "a.py", "body": "OUTSIDE_INLINE",
                        "user": {"type": "User"}, "author_association": "NONE"},
                       {"path": "a.py", "body": "OUR_INLINE",
                        "user": {"type": "User"}, "author_association": "OWNER"})
        with self.gh({"pr view 9": view,
                      f"api repos/{_REPO}/pulls/9/comments?per_page=100 --paginate": inline,
                      f"api repos/{_REPO}/issues/9/comments?per_page=100 --paginate":
                          pages(bot("C1"), bot("C2"))}):
            _mod.refresh_pr_detail("engine", {"number": 9, "updatedAt": "u"})
        text = (_mod.PRS_DIR / "engine" / "9.json").read_text()
        for kept in ("BOT_ONE", "BOT_TWO", "OUR_INLINE"):
            self.assertIn(kept, text)
        self.assertNotIn("OUTSIDE_INLINE", text)


def _review(login, association, submitted, body):
    row = {"id": f"R-{submitted}", "author": {"login": login}, "body": body,
           "state": "COMMENTED", "submittedAt": submitted, "commit": {"oid": "0" * 40}}
    if association is not None:
        row["authorAssociation"] = association
    return row


class PullRequestRecords(_Logged):
    """`repos.<repo>.prs[].reviews` is in the state file every role reads."""

    def record(self, reviews):
        row = {"number": 31, "title": "ours", "headRefName": "topic", "headRefOid": "0" * 40,
               "baseRefName": "master", "author": {"login": "example-owner"},
               "labels": [], "mergeable": "MERGEABLE", "isDraft": False,
               "isCrossRepository": False, "reviews": reviews,
               "updatedAt": "2026-01-01T00:00:00Z", "body": "", "statusCheckRollup": []}

        def fake(argv, cwd=None):
            if argv[:3] != ["gh", "pr", "list"]:
                raise AssertionError(f"unmodelled command: {argv!r}")
            return json.dumps([row])

        with patch.object(_mod, "run_capture", side_effect=fake):
            return _mod._fetch_prs_graphql(_REPO)[0]

    def test_an_outside_review_is_not_in_the_record(self):
        record = self.record([
            _review("example-owner", "OWNER", "2026-01-01T00:00:00Z", "OUR_VERDICT"),
            _review("someone-else", "NONE", "2026-01-02T00:00:00Z",
                    "OUTSIDE_REVIEW Opus recheck required"),
        ])
        self.assertEqual([r["author"] for r in record["reviews"]], ["example-owner"])
        self.assertEqual(record["reviews"][0]["body"], "OUR_VERDICT")
        self.assertNotIn("OUTSIDE_REVIEW", json.dumps(record))

    def test_a_collaborators_review_is_kept_and_an_unannotated_one_is_not(self):
        record = self.record([
            _review("a-collaborator", "COLLABORATOR", "2026-01-01T00:00:00Z", "THEIRS"),
            _review("unannotated", None, "2026-01-02T00:00:00Z", "LATEST"),
        ])
        self.assertEqual([r["author"] for r in record["reviews"]], ["a-collaborator"])
        self.assertEqual(record["reviews"][0]["body"], "THEIRS")
        self.assertNotIn("LATEST", json.dumps(record))

    def test_the_list_asks_for_reviews(self):
        self.assertIn("reviews", _mod._PR_LIST_FIELDS.split(","))

    def test_a_record_cached_before_the_filter_is_not_reused(self):
        self.assertGreaterEqual(_mod.PR_RECORD_SCHEMA, _FIRST_SCHEMA_WITHOUT_OUTSIDE_REVIEWS)


if __name__ == "__main__":
    unittest.main()
