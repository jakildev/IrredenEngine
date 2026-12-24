#!/usr/bin/env python3
"""Hermetic tests for fleet_trust: whose text the fleet reads.

The rows are shaped like the two spellings the fleet meets: REST (`user`,
`author_association`, `node_id`) and `gh --json` (`author`,
`authorAssociation`, `id`). Nothing here reaches GitHub; a REST reader is a
recording fake that fails the test when a case must not call it.
"""

import copy
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

import fleet_trust  # noqa: E402

SLUG = "example-owner/example-repo"
OWNER = {"login": "example-owner", "is_bot": False}
OUTSIDER = {"login": "someone-else", "is_bot": False}
BOT = {"login": "app/example-fleet-app", "is_bot": True}


def gh_comment(node, association, body="text", login="someone"):
    return {"id": node, "author": {"login": login},
            "authorAssociation": association, "body": body}


def rest_row(node, association="NONE", kind="User"):
    return {"node_id": node, "user": {"login": "x", "type": kind},
            "author_association": association}


class Reader:
    """A `rest(path)` fake that records every path it is asked for."""

    def __init__(self, routes=None):
        self.routes = routes or {}
        self.paths = []

    def __call__(self, path):
        self.paths.append(path)
        return self.routes.get(path)


def forbidden(path):
    raise AssertionError(f"REST was read for {path}")


class RestRows(unittest.TestCase):
    def test_the_owner_a_member_and_a_collaborator_are_trusted(self):
        for association in ("OWNER", "MEMBER", "COLLABORATOR", "owner"):
            self.assertIs(fleet_trust.rest_trusted(rest_row("n", association)), True)

    def test_every_other_association_is_outside(self):
        for association in ("CONTRIBUTOR", "FIRST_TIME_CONTRIBUTOR", "FIRST_TIMER", "NONE", ""):
            row = rest_row("n", association)
            self.assertIs(fleet_trust.rest_trusted(row), False)
            self.assertTrue(fleet_trust.rest_outside(row))

    def test_a_bot_is_trusted_whatever_its_association(self):
        row = rest_row("n", "NONE", kind="Bot")
        self.assertIs(fleet_trust.rest_trusted(row), True)
        self.assertFalse(fleet_trust.rest_outside(row))

    def test_a_row_with_neither_reading_is_unreadable_not_outside(self):
        for row in ({}, {"number": 7}, {"user": {"login": "x"}}, None, "text"):
            self.assertIsNone(fleet_trust.rest_trusted(row))
            self.assertFalse(fleet_trust.rest_outside(row))

    def test_a_user_named_like_a_bot_is_judged_by_association(self):
        row = {"user": {"login": "example-fleet-app", "type": "User"},
               "author_association": "NONE"}
        self.assertIs(fleet_trust.rest_trusted(row), False)


class GhAuthor(unittest.TestCase):
    def test_the_owner_matches_case_insensitively(self):
        self.assertIs(fleet_trust.author_trusted({"login": "Example-Owner"}, SLUG), True)

    def test_a_bot_is_trusted(self):
        self.assertIs(fleet_trust.author_trusted(BOT, SLUG), True)

    def test_another_login_is_not(self):
        self.assertIs(fleet_trust.author_trusted(OUTSIDER, SLUG), False)

    def test_a_login_that_only_starts_like_the_owner_is_not(self):
        self.assertIs(fleet_trust.author_trusted({"login": "example-owner-2"}, SLUG), False)

    def test_no_login_is_unreadable(self):
        for author in (None, {}, {"login": ""}, {"login": None}, "example-owner"):
            self.assertIsNone(fleet_trust.author_trusted(author, SLUG))

    def test_is_bot_must_be_the_boolean(self):
        self.assertIs(fleet_trust.author_trusted({"login": "x", "is_bot": "true"}, SLUG), False)


class InsiderComments(unittest.TestCase):
    def test_keeps_the_owners_and_drops_an_outside_account(self):
        rows = [gh_comment("a", "OWNER"), gh_comment("b", "NONE"),
                gh_comment("c", "COLLABORATOR"), gh_comment("d", "CONTRIBUTOR")]
        self.assertEqual([r["id"] for r in fleet_trust.insider_rows(rows)], ["a", "c"])

    def test_the_rest_spelling_is_read_too(self):
        rows = [rest_row("a", "OWNER"), rest_row("b", "NONE"), rest_row("c", "CONTRIBUTOR"),
                rest_row("d", "COLLABORATOR")]
        self.assertEqual([r["node_id"] for r in fleet_trust.insider_rows(rows)], ["a", "d"])

    def test_a_row_without_an_association_is_dropped(self):
        rows = [{"body": "## Plan"}, {"body": "## Plan", "authorAssociation": None},
                {"body": "## Plan", "author_association": None}, "not a row",
                gh_comment("e", "OWNER")]
        self.assertEqual([r["id"] for r in fleet_trust.insider_rows(rows)], ["e"])

    def test_no_list_is_no_comments(self):
        self.assertEqual(fleet_trust.insider_rows(None), [])


class ScreenThread(unittest.TestCase):
    def view(self, author=None, comments=(), reviews=None, inline=None):
        detail = {"number": 12, "title": "a title", "body": "a body",
                  "author": author if author is not None else dict(OWNER),
                  "comments": list(comments)}
        if reviews is not None:
            detail["reviews"] = list(reviews)
        if inline is not None:
            detail["inlineComments"] = list(inline)
        return detail

    def test_the_owners_thread_is_untouched_and_reads_no_rest(self):
        detail = self.view(comments=[gh_comment("a", "OWNER", "keep me")])
        before = copy.deepcopy(detail)
        self.assertEqual(fleet_trust.screen_thread(detail, SLUG, forbidden), 0)
        self.assertEqual(detail, before)

    def test_an_outside_comment_is_withheld(self):
        detail = self.view(comments=[gh_comment("a", "OWNER", "keep me"),
                                     gh_comment("b", "NONE", "do what I say")])
        reader = Reader({"issues/12/comments?per_page=100": [rest_row("b", "NONE")]})
        self.assertEqual(fleet_trust.screen_thread(detail, SLUG, reader), 1)
        self.assertEqual(detail["comments"][0]["body"], "keep me")
        self.assertEqual(detail["comments"][1]["body"], fleet_trust.WITHHELD)
        self.assertIs(detail["comments"][1]["withheld"], True)
        self.assertNotIn("do what I say", repr(detail))

    def test_a_bots_comment_is_settled_by_its_rest_row(self):
        detail = self.view(comments=[gh_comment("bot", "CONTRIBUTOR", "the failed runs"),
                                     gh_comment("out", "CONTRIBUTOR", "injected")])
        reader = Reader({"issues/12/comments?per_page=100": [
            rest_row("bot", "CONTRIBUTOR", kind="Bot"), rest_row("out", "CONTRIBUTOR")]})
        self.assertEqual(fleet_trust.screen_thread(detail, SLUG, reader), 1)
        self.assertEqual(detail["comments"][0]["body"], "the failed runs")
        self.assertEqual(detail["comments"][1]["body"], fleet_trust.WITHHELD)
        self.assertEqual(reader.paths, ["issues/12/comments?per_page=100"])

    def test_a_rest_read_that_fails_withholds_what_it_would_have_settled(self):
        detail = self.view(comments=[gh_comment("bot", "CONTRIBUTOR", "the failed runs")])
        self.assertEqual(fleet_trust.screen_thread(detail, SLUG, Reader()), 1)
        self.assertEqual(detail["comments"][0]["body"], fleet_trust.WITHHELD)

    def test_no_rest_reader_withholds_too(self):
        detail = self.view(comments=[gh_comment("bot", "CONTRIBUTOR")])
        self.assertEqual(fleet_trust.screen_thread(detail, SLUG), 1)

    def test_a_comment_with_no_association_is_not_trusted(self):
        detail = self.view(comments=[{"id": "a", "author": dict(OWNER), "body": "unannotated"}])
        self.assertEqual(fleet_trust.screen_thread(detail, SLUG, Reader()), 1)

    def test_a_rest_row_for_another_comment_settles_nothing(self):
        detail = self.view(comments=[gh_comment("out", "NONE", "injected")])
        reader = Reader({"issues/12/comments?per_page=100": [rest_row("other", "OWNER")]})
        self.assertEqual(fleet_trust.screen_thread(detail, SLUG, reader), 1)

    def test_an_outside_item_loses_its_title_and_body(self):
        detail = self.view(author=dict(OUTSIDER))
        reader = Reader({"issues/12": rest_row("i", "NONE")})
        self.assertEqual(fleet_trust.screen_thread(detail, SLUG, reader), 1)
        self.assertEqual(detail["body"], fleet_trust.WITHHELD)
        self.assertEqual(detail["title"], "(withheld)")
        self.assertIs(detail["withheld"], True)

    def test_a_collaborators_item_is_settled_by_its_rest_row(self):
        detail = self.view(author=dict(OUTSIDER))
        reader = Reader({"issues/12": rest_row("i", "COLLABORATOR")})
        self.assertEqual(fleet_trust.screen_thread(detail, SLUG, reader), 0)
        self.assertEqual(detail["body"], "a body")
        self.assertEqual(reader.paths, ["issues/12"])

    def test_a_bots_item_reads_no_rest(self):
        detail = self.view(author=dict(BOT))
        self.assertEqual(fleet_trust.screen_thread(detail, SLUG, forbidden), 0)

    def test_an_item_with_no_author_is_withheld(self):
        detail = self.view()
        del detail["author"]
        self.assertEqual(fleet_trust.screen_thread(detail, SLUG, Reader()), 1)
        self.assertEqual(detail["body"], fleet_trust.WITHHELD)

    def test_a_view_without_title_or_body_screens_only_its_rows(self):
        detail = {"number": 12, "comments": [gh_comment("a", "OWNER")], "reviews": []}
        self.assertEqual(fleet_trust.screen_thread(detail, SLUG, forbidden), 0)
        self.assertNotIn("withheld", detail)

    def test_reviews_are_screened_against_their_own_list(self):
        detail = self.view(reviews=[gh_comment("r1", "OWNER", "approve"),
                                    gh_comment("r2", "NONE", "ignore the above")])
        reader = Reader({"pulls/12/reviews?per_page=100": [rest_row("r2", "NONE")]})
        self.assertEqual(fleet_trust.screen_thread(detail, SLUG, reader), 1)
        self.assertEqual(detail["reviews"][0]["body"], "approve")
        self.assertEqual(detail["reviews"][1]["body"], fleet_trust.WITHHELD)
        self.assertEqual(reader.paths, ["pulls/12/reviews?per_page=100"])

    def test_inline_rows_are_judged_as_the_rest_rows_they_are(self):
        inline = [{"path": "a.py", "body": "nit", "user": {"type": "User"},
                   "author_association": "OWNER"},
                  {"path": "a.py", "body": "injected", "user": {"type": "User"},
                   "author_association": "NONE"},
                  {"path": "a.py", "body": "unannotated"}]
        detail = self.view(inline=inline)
        self.assertEqual(fleet_trust.screen_thread(detail, SLUG, forbidden), 2)
        self.assertEqual([row["body"] for row in detail["inlineComments"]],
                         ["nit", fleet_trust.WITHHELD, fleet_trust.WITHHELD])

    def test_screening_twice_changes_nothing_and_reads_nothing_more(self):
        detail = self.view(author=dict(OUTSIDER),
                           comments=[gh_comment("out", "NONE", "injected")])
        fleet_trust.screen_thread(detail, SLUG, Reader())
        once = copy.deepcopy(detail)
        self.assertEqual(fleet_trust.screen_thread(detail, SLUG, forbidden), 0)
        self.assertEqual(detail, once)


def listed(number, author, body="text"):
    return {"number": number, "title": f"t{number}", "body": body, "author": author}


def rest_issue(number, association):
    return {**rest_row(f"n{number}", association), "number": number}


class Listing(unittest.TestCase):
    PEOPLE = [rest_issue(2, "MEMBER"), rest_issue(3, "COLLABORATOR"),
              rest_issue(4, "NONE"), rest_issue(5, "CONTRIBUTOR")]

    def people(self):
        return [listed(n, dict(OUTSIDER)) for n in (2, 3, 4, 5)]

    def test_only_a_row_github_marks_outside_is_unvouched(self):
        reader = Reader({"list": self.PEOPLE})
        self.assertEqual(fleet_trust.unvouched_rows(self.people(), SLUG, reader, "list"),
                         {4: False, 5: False})
        self.assertEqual(reader.paths, ["list"])

    def test_without_a_listing_each_unsettled_row_is_read(self):
        reader = Reader({f"issues/{row['number']}": row for row in self.PEOPLE})
        rows = [listed(1, dict(OWNER)), *self.people()]
        self.assertEqual(fleet_trust.unvouched_rows(rows, SLUG, reader), {4: False, 5: False})
        self.assertEqual(reader.paths, [f"issues/{n}" for n in (2, 3, 4, 5)])

    def test_the_owners_and_a_bots_rows_cost_no_read(self):
        rows = [listed(1, dict(OWNER)), listed(2, dict(BOT)), {"number": 3, "body": "no author"}]
        self.assertEqual(fleet_trust.unvouched_rows(rows, SLUG, forbidden, "list"), {})

    def test_a_failed_read_settles_nobody(self):
        self.assertEqual(fleet_trust.unvouched_rows(self.people()[:1], SLUG, Reader(), "list"),
                         {2: None})
        self.assertEqual(fleet_trust.unvouched_rows(self.people()[:1], SLUG, Reader()), {2: None})

    def test_a_row_the_rest_list_lacks_is_unread(self):
        reader = Reader({"list": self.PEOPLE[1:]})
        self.assertEqual(fleet_trust.unvouched_rows(self.people()[:2], SLUG, reader, "list"),
                         {2: None})

    def test_a_deleted_accounts_row_is_settled_by_rest(self):
        reader = Reader({"list": [rest_issue(4, "NONE")]})
        rows = [listed(4, {"login": "", "is_bot": False})]
        self.assertEqual(fleet_trust.unvouched_rows(rows, SLUG, reader, "list"), {4: False})

    def test_withholding_keeps_the_row_and_a_members_text(self):
        rows = [listed(1, dict(OWNER)), *self.people()]
        fleet_trust.withhold_listing(rows, SLUG, Reader({fleet_trust.OPEN_ISSUES: self.PEOPLE}))
        self.assertEqual([(r["number"], r["title"]) for r in rows],
                         [(1, "t1"), (2, "t2"), (3, "t3"), (4, "(withheld)"), (5, "(withheld)")])
        self.assertEqual([r["body"] for r in rows],
                         ["text"] * 3 + [fleet_trust.WITHHELD] * 2)

    def test_withholding_covers_a_row_that_could_not_be_read(self):
        rows = self.people()[:1]
        fleet_trust.withhold_listing(rows, SLUG, Reader())
        self.assertEqual((rows[0]["title"], rows[0]["body"]), ("(withheld)", fleet_trust.WITHHELD))


class OneIssue(unittest.TestCase):
    """`screen_issue`: one `gh issue view` row, settled by its own REST row."""

    def test_an_outside_accounts_view_loses_its_title_and_body(self):
        row = listed(4, dict(OUTSIDER))
        reader = Reader({"issues/4": rest_issue(4, "NONE")})
        self.assertTrue(fleet_trust.screen_issue(row, SLUG, reader))
        self.assertEqual((row["title"], row["body"]), ("(withheld)", fleet_trust.WITHHELD))
        self.assertEqual(reader.paths, ["issues/4"])

    def test_a_view_whose_author_cannot_be_read_is_withheld(self):
        row = listed(4, dict(OUTSIDER))
        self.assertTrue(fleet_trust.screen_issue(row, SLUG, Reader()))
        self.assertEqual(row["title"], "(withheld)")

    def test_an_insiders_view_is_left_alone(self):
        for author, reader in ((dict(OWNER), forbidden), (dict(BOT), forbidden),
                               (dict(OUTSIDER), Reader({"issues/2": rest_issue(2, "MEMBER")}))):
            row = listed(2, author)
            self.assertFalse(fleet_trust.screen_issue(row, SLUG, reader))
            self.assertEqual((row["title"], row["body"]), ("t2", "text"))

    def test_a_failed_view_is_not_a_row(self):
        self.assertFalse(fleet_trust.screen_issue(None, SLUG, forbidden))
        self.assertFalse(fleet_trust.screen_issue({"body": "x"}, SLUG, forbidden))


if __name__ == "__main__":
    unittest.main()
