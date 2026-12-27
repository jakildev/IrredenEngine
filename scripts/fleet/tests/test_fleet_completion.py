"""Tests for fleet_completion.py — the completion contract on a dispatch target.

Pure verdicts against fixtures (the dispatcher fetches, this decides), the
`declined:` grammar, and the CLI line the dispatcher parses.
"""
import json
import os
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import fleet_completion as fc  # noqa: E402

DISPATCHED = 1788714000  # 2026-09-06T17:00:00Z
LABEL = "fleet:claim-mac-pool-3"
HOST_AGENT = "mac-pool-3"
TIMELINE_UNSET = object()


def comment(body, created="2026-09-06T18:00:00Z"):
    """A REST comment row as a pane posts it, under the owner's login."""
    return {"created_at": created, "body": body,
            "user": {"login": "jakildev", "type": "User"}, "author_association": "OWNER"}


def event(kind, created="2026-09-06T18:00:00Z", **fields):
    return {"event": kind, "created_at": created, **fields}


class DeclineGrammar(unittest.TestCase):
    def test_plain_line_matches_and_yields_the_reason(self):
        self.assertEqual(
            fc.declined_since([comment("declined: worker/opus @mac-pool-3 needs a mac host")],
                              HOST_AGENT, DISPATCHED),
            "needs a mac host")

    def test_bold_and_missing_reason(self):
        self.assertEqual(
            fc.declined_since([comment("**declined:** worker/opus @mac-pool-3")],
                              HOST_AGENT, DISPATCHED),
            "no reason given")

    def test_other_agent_and_quoted_grammar_do_not_count(self):
        comments = [
            comment("declined: worker/opus @mac-pool-4 not mine"),
            comment("run `declined: x @mac-pool-3 y` to walk away"),
            comment("the grammar is\n```\ndeclined: x @mac-pool-3 y\n```"),
            comment("see: declined: worker/opus @mac-pool-3 mid-line"),
        ]
        self.assertIsNone(fc.declined_since(comments, HOST_AGENT, DISPATCHED))

    def test_comment_from_before_dispatch_does_not_count(self):
        self.assertIsNone(
            fc.declined_since([comment("declined: worker/opus @mac-pool-3 old",
                                       "2026-09-06T16:00:00Z")],
                              HOST_AGENT, DISPATCHED))

    def test_an_unparseable_stamp_does_not_count(self):
        self.assertIsNone(
            fc.declined_since([comment("declined: a/b @mac-pool-3 ok", "garbage")],
                              HOST_AGENT, DISPATCHED))


class Verdicts(unittest.TestCase):
    def test_released_label_is_finished(self):
        self.assertEqual(fc.assess(LABEL, ["fleet:queued"], [], HOST_AGENT, DISPATCHED)[0],
                         fc.VERDICT_FINISHED)

    def test_released_claim_with_only_claim_label_churn_is_noop(self):
        timeline = []
        for namespace in ("claim", "reviewing", "amending", "resolving", "planning",
                          "stewarding"):
            timeline += [
                event("labeled", label={"name": f"fleet:{namespace}-mac-pool-4"}),
                event("unlabeled", label={"name": f"fleet:{namespace}-mac-pool-4"}),
            ]
        verdict, detail = fc.assess(
            LABEL, ["fleet:queued"], [], HOST_AGENT, DISPATCHED, timeline=timeline)
        self.assertEqual(verdict, fc.VERDICT_NOOP)
        self.assertEqual(detail, "claim released without target progress")

    def test_the_dispatchers_audit_label_is_not_progress(self):
        timeline = [
            event("labeled", label={"name": "fleet:reviewing-mac-pool-3"}),
            event("labeled", label={"name": "fleet:same-provider-review"}),
            event("unlabeled", label={"name": "fleet:reviewing-mac-pool-3"}),
        ]
        self.assertEqual(
            fc.assess(LABEL, [], [], HOST_AGENT, DISPATCHED, timeline=timeline)[0],
            fc.VERDICT_NOOP)
        timeline.append(event("labeled", label={"name": "fleet:approved"}))
        self.assertEqual(
            fc.assess(LABEL, [], [], HOST_AGENT, DISPATCHED, timeline=timeline)[0],
            fc.VERDICT_FINISHED)

    def test_progress_event_since_dispatch_is_finished(self):
        owner = {"user": {"login": "jakildev", "type": "User"},
                 "author_association": "OWNER"}
        progress = [
            event("commented", **owner),
            {"event": "reviewed", "submitted_at": "2026-09-06T18:00:00Z", **owner},
            event("labeled", label={"name": "fleet:approved"}),
            event("head_ref_force_pushed"),
            {"event": "committed", "committer": {"date": "2026-09-06T18:00:00Z"}},
        ]
        for timeline_event in progress:
            with self.subTest(event=timeline_event["event"]):
                self.assertEqual(
                    fc.assess(LABEL, [], [], HOST_AGENT, DISPATCHED,
                              timeline=[timeline_event])[0],
                    fc.VERDICT_FINISHED)

    def test_progress_before_dispatch_does_not_count(self):
        self.assertEqual(
            fc.assess(LABEL, [], [], HOST_AGENT, DISPATCHED,
                      timeline=[event("head_ref_force_pushed",
                                      "2026-09-06T16:00:00Z")])[0],
            fc.VERDICT_NOOP)

    def test_unavailable_timeline_is_unknown(self):
        self.assertEqual(
            fc.assess(LABEL, [], [], HOST_AGENT, DISPATCHED, timeline=None)[0],
            fc.VERDICT_UNKNOWN)
        self.assertEqual(
            fc.assess(LABEL, [], [], HOST_AGENT, DISPATCHED,
                      timeline=[{"event": "commented"}])[0],
            fc.VERDICT_UNKNOWN)

    def test_standing_label_with_no_record_is_abandoned(self):
        verdict, detail = fc.assess(LABEL, [LABEL], [], HOST_AGENT, DISPATCHED)
        self.assertEqual(verdict, fc.VERDICT_ABANDONED)
        self.assertIn(LABEL, detail)

    def test_this_panes_unpublished_review_is_a_handoff(self):
        pending = {"host": "mac", "agent": "pool-3", "edge": "verdict-approve",
                   "phase": "edge-proven", "head": "a" * 40, "dispatch": "d1"}
        for labels in ([LABEL], []):
            verdict, detail = fc.assess(LABEL, labels, [], HOST_AGENT, DISPATCHED, timeline=[],
                                        pending_review=pending)
            self.assertEqual(verdict, fc.VERDICT_HANDOFF)
            self.assertIn("verdict-approve edge-proven", detail)
        declined = [comment("declined: worker/opus @mac-pool-3 no")]
        self.assertEqual(fc.assess(LABEL, [LABEL], declined, HOST_AGENT, DISPATCHED,
                                   pending_review=pending)[0], fc.VERDICT_DECLINED)
        for other in (None, {**pending, "agent": "pool-4"}, {**pending, "host": "linux"}):
            self.assertEqual(fc.assess(LABEL, [LABEL], [], HOST_AGENT, DISPATCHED,
                                       pending_review=other)[0], fc.VERDICT_ABANDONED)

    def test_decline_wins_over_the_standing_label(self):
        verdict, detail = fc.assess(
            LABEL, [LABEL], [comment("declined: worker/opus @mac-pool-3 needs mac")],
            HOST_AGENT, DISPATCHED)
        self.assertEqual(verdict, fc.VERDICT_DECLINED)
        self.assertEqual(detail, "declined this iteration: needs mac")

    def test_an_open_pr_referencing_the_task_means_the_label_rides_it(self):
        by_branch = [{"number": 50, "headRefName": "claude/42-fix", "body": ""}]
        by_body = [{"number": 50, "headRefName": "claude/other", "body": "Closes #42"}]
        for prs in (by_branch, by_body):
            self.assertEqual(
                fc.assess(LABEL, [LABEL], [], HOST_AGENT, DISPATCHED,
                          open_prs=prs, number=42, repo="engine", timeline=None)[0],
                fc.VERDICT_FINISHED)
        unrelated = [{"number": 50, "headRefName": "claude/43-fix", "body": ""}]
        self.assertEqual(
            fc.assess(LABEL, [LABEL], [], HOST_AGENT, DISPATCHED,
                      open_prs=unrelated, number=42, repo="engine")[0],
            fc.VERDICT_ABANDONED)

    def test_a_parked_pr_still_counts_as_coverage(self):
        # The iteration produced a PR; the work is on it, not in a worktree
        # to salvage — the opposite of abandoned.
        parked = [{"number": 50, "headRefName": "claude/42-fix", "body": "",
                   "labels": [{"name": "fleet:parked"}]}]
        self.assertEqual(
            fc.assess(LABEL, [LABEL], [], HOST_AGENT, DISPATCHED,
                      open_prs=parked, number=42, repo="engine")[0],
            fc.VERDICT_FINISHED)

    def test_no_pr_list_means_no_coverage_test(self):
        self.assertEqual(
            fc.assess("fleet:amending-mac-pool-3", ["fleet:amending-mac-pool-3"], [],
                      HOST_AGENT, DISPATCHED)[0],
            fc.VERDICT_ABANDONED)

    def test_label_names_accepts_both_github_spellings(self):
        self.assertEqual(fc.label_names([{"name": "a"}, "b", {"x": 1}]), ["a", "b", ""])


class MergeVerdicts(unittest.TestCase):
    """The claimless kind: no label to read released, so `finished` is the
    merger's own mark on the PR since dispatch."""

    def _assess(self, labels=(), comments=(), updated_at="2026-09-06T16:00:00Z", **pull):
        return fc.assess_merge(list(labels), list(comments), HOST_AGENT, DISPATCHED,
                               updated_at=updated_at, **pull)[0]

    def test_no_mark_on_a_conflicting_pr_is_abandoned(self):
        self.assertEqual(self._assess(mergeable=False), "abandoned")

    def test_outcome_label_counts_only_with_updated_at_since_dispatch(self):
        for label in sorted(fc.MERGE_OUTCOME_LABELS):
            with self.subTest(label=label):
                self.assertEqual(self._assess([label], updated_at="2026-09-06T17:30:00Z",
                                              mergeable=False), "finished")
                self.assertEqual(self._assess([label], updated_at="2026-09-06T16:59:59Z",
                                              mergeable=False), "abandoned")

    def test_merger_signoff_comment_since_dispatch_is_finished(self):
        body = "Merger: whitespace-only conflicts auto-resolved. " + fc.MERGER_SIGNOFF
        self.assertEqual(self._assess(comments=[comment(body)], mergeable=False), "finished")
        self.assertEqual(self._assess(comments=[comment(body, "2026-09-06T16:00:00Z")],
                                      mergeable=False), "abandoned")
        self.assertEqual(self._assess(comments=[comment("Reviewer: looks fine")],
                                      mergeable=False), "abandoned")

    def test_mergeable_closed_or_merged_is_finished(self):
        self.assertEqual(self._assess(mergeable=True), "finished")
        self.assertEqual(self._assess(state="closed"), "finished")
        self.assertEqual(self._assess(merged=True), "finished")
        # Still computing is not a verdict.
        self.assertEqual(self._assess(mergeable=None), "abandoned")

    def test_decline_wins(self):
        self.assertEqual(
            self._assess(["fleet:merger-cooldown"],
                         [comment("declined: merger/sonnet @mac-pool-3 gone")],
                         updated_at="2026-09-06T18:00:00Z", mergeable=True),
            "declined")


class Cli(unittest.TestCase):
    def _run(self, issue, comments, prs=None, timeline=TIMELINE_UNSET, **extra):
        with tempfile.TemporaryDirectory() as tmp:
            paths = {}
            pull = extra.pop("pull", None)
            for name, data in (("issue", issue), ("comments", comments), ("prs", prs),
                               ("timeline", timeline),
                               ("pull", pull)):
                if data is None and name != "timeline":
                    continue
                if data is TIMELINE_UNSET:
                    continue
                paths[name] = os.path.join(tmp, name + ".json")
                with open(paths[name], "w", encoding="utf-8") as handle:
                    json.dump(data, handle)
            script = os.path.join(os.path.dirname(fc.__file__), "fleet_completion.py")
            argv = [sys.executable, script,
                    "assess", "--claim-label", LABEL, "--host-agent", HOST_AGENT,
                    "--since", str(DISPATCHED), "--issue-json", paths["issue"],
                    "--comments-json", paths["comments"]]
            if "prs" in paths:
                argv += ["--prs-json", paths["prs"]]
            if "timeline" in paths:
                argv += ["--timeline-json", paths["timeline"]]
            if "pull" in paths:
                argv += ["--pr-json", paths["pull"]]
            for key, value in extra.items():
                argv += [f"--{key}", str(value)]
            out = subprocess.run(argv, capture_output=True, text=True, check=True).stdout
            return out.rstrip("\r\n").split("\t")

    def test_wait_receipt_without_own_comment(self):
        with tempfile.TemporaryDirectory() as state:
            for kind in ("task", "merge"):
                line = f"{kind}:engine:42"
                args = {"target": line, "state-dir": state, "kind": kind}
                for agent, when, expected in ((HOST_AGENT, DISPATCHED-1, False),
                                              ("mac-pool-2", DISPATCHED, False),
                                              (HOST_AGENT, DISPATCHED, True)):
                    path = fc.fleet_decline.receipt_path(state, line, agent)
                    path.parent.mkdir(exist_ok=True)
                    path.write_text(json.dumps(dict(target=line, agent=agent, time=when)))
                    verdict = self._run({"labels": []}, [], **args)[0]
                    self.assertEqual(verdict == "declined", expected, (kind, agent, when))

    def test_line_carries_verdict_updated_at_and_detail(self):
        issue = {"labels": [{"name": LABEL}], "updated_at": "2026-09-06T18:30:00Z"}
        self.assertEqual(
            self._run(issue, [comment("declined: worker/opus @mac-pool-3 needs mac")]),
            ["declined", "2026-09-06T18:30:00Z", "declined this iteration: needs mac"])

    def test_pr_list_and_number_drive_the_coverage_test(self):
        issue = {"labels": [{"name": LABEL}], "updated_at": "x"}
        prs = [{"number": 50, "headRefName": "claude/42-fix", "body": ""}]
        self.assertEqual(self._run(issue, [], prs, number=42, repo="engine")[0], "finished")
        self.assertEqual(self._run(issue, [], None, number=42)[0], "abandoned")

    def test_a_bare_label_array_is_accepted(self):
        self.assertEqual(self._run(["fleet:queued"], []), ["finished", "", f"{LABEL} released"])

    def test_timeline_drives_noop_and_unknown(self):
        issue = {"labels": [], "updated_at": "2026-09-06T18:30:00Z"}
        self.assertEqual(self._run(issue, [], timeline=[])[0], "noop")
        self.assertEqual(self._run(issue, [], timeline=None)[0], "unknown")

    def test_an_outside_comment_leaves_a_released_claim_a_noop(self):
        issue = {"labels": [], "updated_at": "2026-09-06T18:30:00Z",
                 "repository_url": "https://api.github.com/repos/jakildev/IrredenEngine"}
        outside = event("commented", user={"login": "someone-else", "type": "User"},
                        author_association="NONE")
        ours = event("commented", user={"login": "jakildev", "type": "User"},
                     author_association="OWNER")
        self.assertEqual(self._run(issue, [], timeline=[outside])[0], "noop")
        self.assertEqual(self._run(issue, [], timeline=[outside, ours])[0], "finished")

    def test_kind_merge_selects_the_claimless_contract(self):
        issue = {"labels": [], "updated_at": "2026-09-06T16:00:00Z"}
        self.assertEqual(self._run(issue, [], kind="merge",
                                   pull={"state": "open", "merged": False, "mergeable": False})[0],
                         "abandoned")
        self.assertEqual(self._run(issue, [], kind="merge",
                                   pull={"state": "open", "merged": False, "mergeable": True}),
                         ["finished", "2026-09-06T16:00:00Z",
                          "PR is MERGEABLE; nothing left to resolve"])
        # Without the pull object the labels and comments still decide.
        self.assertEqual(self._run({"labels": ["fleet:merger-cooldown"],
                                    "updated_at": "2026-09-06T17:30:00Z"}, [], kind="merge")[0],
                         "finished")


class TimelineAuthors(unittest.TestCase):
    """An event only a bystander made is not progress on the target."""

    HOME = "https://api.github.com/repos/jakildev/IrredenEngine"
    OWNER = {"user": {"login": "jakildev", "type": "User"}, "author_association": "OWNER"}
    OUTSIDE = {"user": {"login": "someone-else", "type": "User"}, "author_association": "NONE"}
    BOT = {"user": {"login": "fleet-mac[bot]", "type": "Bot"},
           "author_association": "CONTRIBUTOR"}
    # Rows that do not say who wrote them.
    UNSETTLED = ({}, {"user": None, "author_association": None},
                 {"user": {"login": "jakildev", "type": "User"}})

    def progress(self, *events, home=HOME):
        return fc.timeline_progress_since(list(events), DISPATCHED, home)

    def test_an_outside_comment_or_review_is_not_progress(self):
        for kind in ("commented", "reviewed"):
            self.assertIsNone(self.progress(event(kind, **self.OUTSIDE)), kind)
            self.assertEqual(self.progress(event(kind, **self.OWNER)), kind)
            self.assertEqual(self.progress(event(kind, **self.BOT)), kind)

    def test_text_whose_author_cannot_be_settled_is_not_progress(self):
        for author in self.UNSETTLED:
            source = {"issue": dict(author, repository_url=self.HOME)}
            owner = self.OWNER["user"]
            for row in (event("commented", **author), event("reviewed", **author),
                        event("cross-referenced", actor=owner, source=source),
                        event("line-commented", comments=[author]),
                        event("commit-commented", comments=[author, self.OUTSIDE])):
                with self.subTest(event=row["event"], author=author):
                    self.assertIsNone(self.progress(row))
        for comments in ({}, {"comments": None}, {"comments": []}):
            with self.subTest(comments=comments):
                self.assertIsNone(self.progress(event("line-commented", **comments)))

    def test_a_subscription_or_a_mention_is_nobodys_progress(self):
        for kind in ("mentioned", "subscribed", "unsubscribed"):
            self.assertIsNone(self.progress(event(kind, actor={"login": "jakildev"})), kind)

    def reference(self, actor, author, repository_url=HOME):
        return event("cross-referenced", actor=actor,
                     source={"issue": dict(author, repository_url=repository_url)})

    def test_a_cross_reference_counts_only_from_an_insider_in_this_repository(self):
        owner = self.OWNER["user"]
        self.assertEqual(self.progress(self.reference(owner, self.OWNER)), "cross-referenced")
        self.assertIsNone(self.progress(self.reference(owner, self.OUTSIDE)))
        # The owner of another repository is not this one's.
        elsewhere = "https://api.github.com/repos/someone-else/fork"
        self.assertIsNone(self.progress(self.reference(owner, self.OWNER, elsewhere)))
        self.assertIsNone(self.progress(self.reference(owner, self.OWNER), home=None))
        self.assertIsNone(self.progress(event("cross-referenced", actor=owner)))

    def test_a_cross_reference_is_judged_by_who_made_it(self):
        """Any account can comment on the owner's issue; the source issue
        still reads OWNER."""
        member = {"user": {"login": "a-member", "type": "User"},
                  "author_association": "MEMBER"}
        for actor in (self.OUTSIDE["user"], None, {}, {"type": "User"}, member["user"]):
            with self.subTest(actor=actor):
                self.assertIsNone(self.progress(self.reference(actor, self.OWNER)))
        nameless = dict(self.OWNER, user=None)
        self.assertIsNone(self.progress(self.reference({"type": "User"}, nameless)))
        for actor, author in ((self.BOT["user"], self.OWNER), (self.OWNER["user"], self.BOT),
                              (member["user"], member)):
            with self.subTest(actor=actor):
                self.assertEqual(self.progress(self.reference(actor, author)),
                                 "cross-referenced")

    def test_a_commit_reference_counts_only_from_this_repository(self):
        """A commit pushed to anyone's fork puts `referenced` on the thread."""
        def commit(url, home=self.HOME):
            return self.progress(event("referenced", actor=self.OWNER["user"], commit_url=url),
                                 home=home)

        self.assertEqual(commit(f"{self.HOME}/commits/abc"), "referenced")
        self.assertIsNone(commit("https://api.github.com/repos/someone-else/IrredenEngine/commits/abc"))
        self.assertIsNone(commit(f"{self.HOME}-fork/commits/abc"))
        self.assertIsNone(commit(None))
        self.assertIsNone(commit(f"{self.HOME}/commits/abc", home=None))

    def test_grouped_inline_comments_count_when_an_insider_wrote_one(self):
        self.assertIsNone(self.progress(event("line-commented", comments=[self.OUTSIDE])))
        self.assertEqual(
            self.progress(event("line-commented", comments=[self.OUTSIDE, self.OWNER])),
            "line-commented")

    def test_an_event_that_takes_write_access_still_counts(self):
        self.assertEqual(self.progress(event("labeled", label={"name": "fleet:needs-plan"})),
                         "labeled")
        self.assertEqual(self.progress(event("committed")), "committed")

    def test_an_insider_event_is_found_past_an_outside_one(self):
        self.assertEqual(
            self.progress(event("commented", **self.OUTSIDE), event("closed")), "closed")


class MarkerAuthors(unittest.TestCase):
    """A marker counts only from the fleet's own accounts."""

    DECLINE = "declined: worker/opus @mac-pool-3 not today"
    SIGNOFF = "Merger: resolved. " + fc.MERGER_SIGNOFF

    @staticmethod
    def app(login, owner):
        return {"user": {"login": login, "type": "Bot"}, "author_association": "CONTRIBUTOR",
                "performed_via_github_app": {"owner": {"login": owner}}}

    def rows(self, body):
        def person(association):
            return dict(comment(body), user={"login": "someone-else", "type": "User"},
                        author_association=association)

        ours = [comment(body), dict(comment(body), **self.app("fleet-mac[bot]", "jakildev"))]
        others = [person("NONE"), person("MEMBER"), person("COLLABORATOR"),
                  dict(comment(body), **self.app("github-actions[bot]", "github")),
                  {"created_at": "2026-09-06T18:00:00Z", "body": body},
                  dict(comment(body), user=None)]
        return ours, others

    def test_only_the_fleet_declines(self):
        ours, others = self.rows(self.DECLINE)
        for row in ours:
            with self.subTest(user=row["user"]):
                self.assertEqual(fc.declined_since([row], HOST_AGENT, DISPATCHED), "not today")
        for row in others:
            with self.subTest(row=row):
                self.assertIsNone(fc.declined_since([row], HOST_AGENT, DISPATCHED))

    def test_only_the_fleets_merger_signoff_finishes(self):
        def verdict(row):
            return fc.assess_merge([], [row], HOST_AGENT, DISPATCHED, mergeable=False)[0]

        ours, others = self.rows(self.SIGNOFF)
        for row in ours:
            with self.subTest(user=row["user"]):
                self.assertEqual(verdict(row), fc.VERDICT_FINISHED)
        for row in others:
            with self.subTest(row=row):
                self.assertEqual(verdict(row), fc.VERDICT_ABANDONED)


if __name__ == "__main__":
    unittest.main()
