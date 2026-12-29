#!/usr/bin/env python3
"""fleet-retro: round counts from label events, red hours, footprint, the
comparison with the previous record, and what a failed read leaves behind."""

import contextlib
import datetime as dt
import importlib.machinery
import importlib.util
import io
import json
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

SUBJECT = Path(__file__).resolve().parents[1] / "fleet-retro"
if not SUBJECT.is_file():
    print(f"SKIP: {SUBJECT} is missing", file=sys.stderr)
    sys.exit(3)
LOADER = importlib.machinery.SourceFileLoader("fleet_retro", str(SUBJECT))
SPEC = importlib.util.spec_from_loader(LOADER.name, LOADER)
retro = importlib.util.module_from_spec(SPEC)
LOADER.exec_module(retro)

SINCE = dt.datetime(2030, 1, 1, tzinfo=dt.timezone.utc)
UNTIL = dt.datetime(2030, 1, 8, tzinfo=dt.timezone.utc)
FIX, OK, RECHECK, RED = (retro.NEEDS_FIX, retro.APPROVED, retro.RECHECK, retro.CHECKS_RED)
LISTING = "\n".join([
    "100644 blob aaa    2048\tCLAUDE.md",
    "100644 blob aaa    1024\tengine/render/CLAUDE.md",
    "100644 blob aaa    4096\tdocs/agents/FLEET.md",
    "100644 blob aaa    1024\t.claude/skills/simplify/SKILL.md",
    "100755 blob aaa    3072\tscripts/fleet/fleet-retro",
    "100644 blob aaa    5120\tscripts/fleet/tests/test_fleet_retro.py",
    "100644 blob aaa    9999\tengine/render/src/renderer.cpp",
    "160000 commit bbb       -\tthird_party/sub",
])


def at(day, hour=0, minute=0):
    return f"2030-01-{day:02d}T{hour:02d}:{minute:02d}:00Z"


def pr(number, merged, labels=(), files=(("engine/a.cpp", 50),), created=None):
    changed = sum(lines for _, lines in files)
    return {"number": number, "createdAt": created or merged,
            "mergedAt": merged, "updatedAt": merged, "additions": changed, "deletions": 0,
            "files": [list(f) for f in files], "labels": [list(event) for event in labels]}


def red(number, *spans, created=None):
    return {"number": number, "createdAt": created or spans[0][0],
            "spans": [list(span) for span in spans]}


def rounds(count, day=2):
    return [(at(day, 1, n), FIX) for n in range(count)]


class ReadPr(unittest.TestCase):
    def test_rounds_are_needs_fix_events(self):
        row = retro.read_pr(pr(1, at(3), rounds(2) + [(at(2, 2), OK)]))
        self.assertEqual(row["rounds"], 2)

    def test_no_label_events_is_zero_rounds_and_no_timings(self):
        row = retro.read_pr(pr(1, at(3)))
        self.assertEqual((row["rounds"], row["recheck_blocks"], row["approved_then_red"]),
                         (0, 0, False))
        self.assertIsNone(row["first_verdict_minutes"])
        self.assertIsNone(row["approval_to_merge_hours"])

    def test_recheck_block_needs_the_recheck_directly_before(self):
        blocked = retro.read_pr(pr(1, at(3), [(at(2, 1), RECHECK), (at(2, 2), FIX)]))
        approved_between = retro.read_pr(
            pr(2, at(3), [(at(2, 1), RECHECK), (at(2, 2), OK), (at(2, 3), FIX)]))
        self.assertEqual((blocked["recheck_blocks"], approved_between["recheck_blocks"]), (1, 0))

    def test_a_red_check_in_the_second_of_the_approval_counts_by_its_order(self):
        after = retro.read_pr(pr(1, at(3), [(at(2, 1), OK), (at(2, 1), RED)]))
        before = retro.read_pr(pr(2, at(3), [(at(2, 1), RED), (at(2, 1), OK)]))
        later_again = retro.read_pr(pr(3, at(3), [(at(2, 1), RED), (at(2, 1), OK),
                                                  (at(2, 1), FIX), (at(2, 1), RED)]))
        self.assertEqual([row["approved_then_red"] for row in (after, before, later_again)],
                         [True, False, True])

    def test_label_events_of_one_second_keep_their_timeline_order(self):
        blocked = retro.read_pr(pr(1, at(3), [(at(2, 1), RECHECK), (at(2, 1), FIX)]))
        reversed_ = retro.read_pr(pr(2, at(3), [(at(2, 1), FIX), (at(2, 1), RECHECK)]))
        self.assertEqual((blocked["recheck_blocks"], reversed_["recheck_blocks"]), (1, 0))

    def test_red_checks_count_only_after_an_approval(self):
        after = retro.read_pr(pr(1, at(3), [(at(2, 1), OK), (at(2, 2), RED)]))
        before = retro.read_pr(pr(2, at(3), [(at(2, 1), RED), (at(2, 2), OK)]))
        never_approved = retro.read_pr(pr(3, at(3), [(at(2, 1), RED)]))
        self.assertEqual([after["approved_then_red"], before["approved_then_red"],
                          never_approved["approved_then_red"]], [True, False, False])

    def test_fleet_tooling_is_a_majority_of_changed_lines(self):
        mostly = retro.read_pr(pr(1, at(3), files=(("scripts/fleet/x", 60), ("docs/y.md", 40))))
        half = retro.read_pr(pr(2, at(3), files=(("scripts/fleet/x", 50), ("docs/y.md", 50))))
        no_files = retro.read_pr(pr(3, at(3), files=()))
        self.assertEqual([mostly["fleet_tooling"], half["fleet_tooling"],
                          no_files["fleet_tooling"]], [True, False, False])

    def test_timings(self):
        row = retro.read_pr(pr(1, at(2, 6), [(at(2, 0, 30), FIX), (at(2, 3), OK)], created=at(2)))
        self.assertEqual((row["first_verdict_minutes"], row["approval_to_merge_hours"]),
                         (30.0, 3.0))


class Summarize(unittest.TestCase):
    def numbers(self, prs, red=()):
        return retro.summarize({"prs": prs, "red_issues": list(red)}, SINCE, UNTIL)

    def test_window_takes_its_start_and_leaves_its_end(self):
        prs = [pr(1, at(1)), pr(2, at(8)), pr(3, "2029-12-31T23:59:59Z"), pr(4, at(7, 23, 59))]
        self.assertEqual(self.numbers(prs)["merged"], 2)

    def test_round_budget(self):
        prs = [pr(1, at(2), rounds(3)), pr(2, at(2), rounds(4)), pr(3, at(2), rounds(6)),
               pr(4, at(2))]
        got = self.numbers(prs)
        self.assertEqual((got["rounds"], got["past_budget"], got["rounds_past_budget"]),
                         (13, 2, 4))
        self.assertEqual((got["past_budget_per_100"], got["zero_round_share"]), (50.0, 25.0))
        self.assertEqual(got["rounds_per_pr"], 3.25)

    def test_large_fleet_tooling_mean(self):
        big = (("scripts/fleet/x", 1000),)
        prs = [pr(1, at(2), rounds(6), big), pr(2, at(2), rounds(2), big),
               pr(3, at(2), rounds(9), (("scripts/fleet/x", 999),)),
               pr(4, at(2), rounds(9), (("engine/a.cpp", 5000),))]
        got = self.numbers(prs)
        self.assertEqual((got["large_fleet_tooling"], got["large_fleet_tooling_mean_rounds"]),
                         (2, 4.0))
        self.assertEqual(got["fleet_tooling_share"], 75.0)

    def test_top_threads_are_five_at_most_and_leave_out_clean_prs(self):
        prs = [pr(n, at(2), rounds(n)) for n in range(0, 8)]
        top = self.numbers(prs)["top_threads"]
        self.assertEqual([t["number"] for t in top], [7, 6, 5, 4, 3])
        self.assertEqual([t["number"] for t in self.numbers([pr(1, at(2))])["top_threads"]], [])

    def test_empty_period(self):
        got = self.numbers([])
        self.assertEqual((got["merged"], got["rounds_per_pr"], got["past_budget_per_100"],
                          got["large_fleet_tooling_mean_rounds"]), (0, 0.0, 0.0, 0.0))
        self.assertIsNone(got["first_verdict_minutes_median"])

    def test_red_hours_merge_overlaps_and_stay_inside_the_period(self):
        issues = [
            red(1, (at(2, 0), at(2, 10))),
            red(2, (at(2, 5), at(2, 12))),
            red(3, (at(2, 6), at(2, 7))),
            red(4, ("2029-12-31T20:00:00Z", at(1, 2))),
            red(5, (at(7, 22), None)),
            red(6, (at(9), at(10))),
            red(7, ("2029-12-01T00:00:00Z", "2029-12-02T00:00:00Z")),
        ]
        got = self.numbers([], issues)
        self.assertEqual(got["master_red_hours"], 12 + 2 + 2)
        self.assertEqual(got["master_red_issues"], 4)

    def test_red_hours_leave_out_the_gap_before_a_reopen(self):
        reopened = red(1, (at(2, 8), at(2, 9)), (at(2, 13), at(2, 14)))
        got = self.numbers([], [reopened])
        self.assertEqual((got["master_red_hours"], got["master_red_issues"]), (2.0, 1))

    def test_open_spans_follow_close_and_reopen_events(self):
        close, reopen = True, False
        self.assertEqual(retro.open_spans(at(2), []), [[at(2), None]])
        self.assertEqual(retro.open_spans(at(2), [(at(3), close)]), [[at(2), at(3)]])
        self.assertEqual(
            retro.open_spans(at(2), [(at(5), reopen), (at(3), close), (at(4), close),
                                     (at(6), reopen)]),
            [[at(2), at(3)], [at(5), None]])

    def test_a_close_and_reopen_in_one_second_keep_their_timeline_order(self):
        close, reopen = True, False
        events = [(at(2, 9), close), (at(2, 9), reopen), (at(2, 14), close)]
        self.assertEqual(retro.open_spans(at(2, 8), events),
                         [[at(2, 8), at(2, 9)], [at(2, 9), at(2, 14)]])
        self.assertEqual(retro.open_spans(at(2, 8), [events[2], *events[:2]]),
                         [[at(2, 8), at(2, 9)], [at(2, 9), at(2, 14)]])
        got = self.numbers([], [red(1, (at(2, 8), at(2, 9)), (at(2, 9), at(2, 14)))])
        self.assertEqual((got["master_red_hours"], got["master_red_issues"]), (6.0, 1))


class FootprintAndCompare(unittest.TestCase):
    def test_footprint_sorts_instruction_files_from_fleet_tooling(self):
        self.assertEqual(retro.footprint(LISTING),
                         {"instruction_kib": 8, "fleet_tooling_kib": 8})

    def record(self, **numbers):
        base = dict.fromkeys(retro.WATCHED, 10)
        base.update(numbers)
        return {"numbers": base}

    def worse(self, now, before):
        rows = retro.compare(self.record(rounds_per_pr=now), self.record(rounds_per_pr=before))
        return {key: flag for key, _, _, _, flag in rows}["rounds_per_pr"]

    def test_worse_is_a_rise_past_a_quarter(self):
        self.assertEqual([self.worse(12.6, 10), self.worse(12.5, 10), self.worse(8, 10),
                          self.worse(1, 0), self.worse(0, 0)],
                         [True, False, False, True, False])

    def test_first_record_marks_nothing(self):
        rows = retro.compare(self.record(), None)
        self.assertEqual({(before, flag) for _, _, before, _, flag in rows}, {(None, False)})
        self.assertEqual([key for key, *_ in rows], list(retro.WATCHED))


class Fetch(unittest.TestCase):
    def test_pages_stop_at_the_period_and_timelines_are_followed(self):
        def node(number, updated, more=False):
            return {"number": number, "createdAt": updated, "mergedAt": updated,
                    "updatedAt": updated, "additions": 1, "deletions": 2,
                    "files": {"nodes": [{"path": "a", "additions": 1, "deletions": 2}]},
                    "timelineItems": {
                        "pageInfo": {"hasNextPage": more, "endCursor": "t1"},
                        "nodes": [{"createdAt": updated, "label": {"name": FIX}}, {}]}}
        calls = []

        def graphql(query, **variables):
            calls.append((query, variables.get("cursor"), variables.get("number")))
            if query is retro.TIMELINE_QUERY:
                return {"pullRequest": {"timelineItems": {
                    "pageInfo": {"hasNextPage": False, "endCursor": None},
                    "nodes": [{"createdAt": at(3), "label": {"name": OK}}]}}}
            def red_node(number, created, updated, *events):
                return {"number": number, "createdAt": created, "updatedAt": updated,
                        "timelineItems": {"nodes": [
                            {"__typename": kind, "createdAt": moment}
                            for kind, moment in events]}}
            if query is retro.OPEN_RED_QUERY:
                return {"issues": {"pageInfo": {"hasNextPage": False, "endCursor": None},
                                   "nodes": [red_node(9, "2029-06-01T00:00:00Z",
                                                      "2029-06-01T00:00:00Z")]}}
            if query is retro.CLOSED_RED_QUERY:
                return {"issues": {"pageInfo": {"hasNextPage": True, "endCursor": "i1"},
                                   "nodes": [red_node(8, at(2), at(5),
                                                      ("ClosedEvent", at(3)),
                                                      ("ReopenedEvent", at(4)),
                                                      ("ClosedEvent", at(5))),
                                             red_node(7, "2029-06-01T00:00:00Z",
                                                      "2029-06-02T00:00:00Z",
                                                      ("ClosedEvent", "2029-06-02T00:00:00Z"))]}}
            if variables.get("cursor") is None:
                return {"pullRequests": {"pageInfo": {"hasNextPage": True, "endCursor": "p1"},
                                         "nodes": [node(1, at(5), more=True), node(2, at(4))]}}
            return {"pullRequests": {"pageInfo": {"hasNextPage": True, "endCursor": "p2"},
                                     "nodes": [node(3, at(2)), node(4, "2029-12-30T00:00:00Z")]}}

        with mock.patch.object(retro, "graphql", graphql):
            data = retro.fetch("owner/name", at(1))
        self.assertEqual([p["number"] for p in data["prs"]], [1, 2, 3])
        self.assertEqual(data["prs"][0]["labels"], [[at(5), FIX], [at(3), OK]])
        self.assertEqual(data["prs"][0]["files"], [["a", 3]])
        self.assertEqual(data["red_issues"], [
            red(9, ("2029-06-01T00:00:00Z", None)),
            red(8, (at(2), at(3)), (at(4), at(5)))])
        self.assertEqual([c[1] for c in calls if c[0] is retro.PR_QUERY], [None, "p1"])

    def test_a_failed_or_unreadable_read_raises(self):
        answers = [
            subprocess.CompletedProcess([], 1, "", "boom"),
            subprocess.CompletedProcess([], 0, "not json", ""),
            subprocess.CompletedProcess([], 0, '{"errors": []}', ""),
            subprocess.TimeoutExpired("gh", 1),
        ]
        for answer in answers:
            effect = {"side_effect": answer} if isinstance(answer, Exception) else {
                "return_value": answer}
            with mock.patch.object(retro.fleet_github, "run", **effect):
                with self.assertRaises(retro.ReadError):
                    retro.graphql(retro.PR_QUERY, owner="o", name="n", cursor=None)


class Main(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.out = self.root / "out"
        patches = [
            mock.patch.object(retro, "fetch", side_effect=AssertionError("live GitHub read")),
            mock.patch.object(retro, "tree_listing", return_value=LISTING),
            mock.patch.dict(os.environ, {"HOME": str(self.root), "USERPROFILE": str(self.root)}),
        ]
        for patch in patches:
            patch.start()
            self.addCleanup(patch.stop)
        # The caller's own feedback directory is never this fixture's: the
        # environment patch above puts it back when the case ends.
        os.environ.pop("FLEET_FEEDBACK_DIR", None)

    def run_main(self, prs, until, *extra):
        source = self.root / "input.json"
        source.write_text(json.dumps({"prs": prs, "red_issues": []}))
        stdout, stderr = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
            code = retro.main(["--input", str(source), "--out", str(self.out),
                               "--until", until, *extra])
        return code, stdout.getvalue(), stderr.getvalue()

    def test_record_then_a_worse_second_period(self):
        code, text, _ = self.run_main([pr(1, at(2), rounds(1)), pr(2, at(3))], at(8))
        self.assertEqual(code, 0)
        self.assertIn("no earlier record", text)
        self.assertNotIn("WORSE", text)
        first = json.loads((self.out / "engine-7d-2030-01-08.json").read_text())
        self.assertEqual((first["numbers"]["rounds"], first["numbers"]["instruction_kib"],
                          first["since"], first["days"]), (1, 8, at(1), 7))

        code, text, _ = self.run_main([pr(3, at(9), rounds(5)), pr(4, at(10))], at(15))
        self.assertEqual(code, 0)
        self.assertIn("WORSE blocking review rounds per merged PR: 2.5 (was 0.5)", text)
        self.assertIn("      instruction files, KiB: 8 (was 8)", text)
        self.assertIn("  most rounds: #3 (5 rounds, 50 lines)", text)
        self.assertNotIn("#4", text)

    def test_a_retry_of_one_pass_keeps_the_first_runs_baseline(self):
        self.run_main([pr(1, at(2), rounds(1))], at(8))
        week = [pr(2, at(12), rounds(5, day=12))]
        want = "WORSE blocking review rounds per merged PR: 5.0 (was 1.0)"
        for until in (at(15, 8), at(15, 9), at(16, 1), at(18, 12)):
            with self.subTest(until=until):
                code, text, _ = self.run_main(week, until)
                self.assertEqual(code, 0)
                self.assertIn(want, text)
        self.assertEqual(sorted(p.name for p in self.out.iterdir()),
                         ["engine-7d-2030-01-08.json", "engine-7d-2030-01-15.json",
                          "engine-7d-2030-01-16.json", "engine-7d-2030-01-18.json"])
        code, text, _ = self.run_main(week, at(19, 0))
        self.assertIn("5.0 (was 5.0)", text)

    def test_a_file_that_is_not_a_record_is_never_the_baseline(self):
        self.out.mkdir()
        for name, text in (("engine-7d-2030-01-01.json", "[1, 2]"),
                           ("engine-7d-2030-01-02.json", json.dumps({"days": 7})),
                           ("engine-7d-2029-12-31.json",
                            json.dumps({"days": 7, "numbers": {"rounds_per_pr": 1.0}})),
                           ("engine-7d-2030-01-03.json",
                            json.dumps({"days": 7, "until": "soon", "numbers": {}})),
                           ("engine-7d-2030-01-04.json",
                            json.dumps({"days": 7, "until": at(4), "numbers": []}))):
            (self.out / name).write_text(text)
        code, text, _ = self.run_main([pr(2, at(10), rounds(4))], at(15))
        self.assertEqual(code, 0)
        self.assertNotIn("(was", text)
        (self.out / "engine-7d-2030-01-05.json").write_text(json.dumps(
            {"days": 7, "until": at(5),
             "numbers": {"rounds_per_pr": "1.0", "master_red_hours": True}}))
        code, text, _ = self.run_main([pr(2, at(10), rounds(4))], at(15))
        self.assertEqual(code, 0)
        self.assertNotIn("WORSE", text)
        self.assertNotIn("(was", text)

    def test_the_default_directory_is_one_the_weekly_review_may_write_under_codex(self):
        import fleet_codex
        home = self.root.resolve()
        for extra in ({}, {"FLEET_FEEDBACK_DIR": str(home / "elsewhere")}):
            with self.subTest(extra=extra), mock.patch.dict(os.environ, extra), \
                    mock.patch.object(fleet_codex, "_git_dirs",
                                      return_value=(str(home / "git"), str(home / "common"))):
                roots = [Path(root) for root in
                         fleet_codex.writable_roots(home / "worktree", home / "state")]
                out = Path(retro.default_out()).resolve()
                self.assertTrue(any(out.is_relative_to(root) for root in roots), (out, roots))

    def test_a_run_with_no_out_writes_under_the_feedback_directory(self):
        source = self.root / "input.json"
        source.write_text(json.dumps({"prs": [pr(1, at(2), rounds(1))], "red_issues": []}))
        configured = self.root / "configured"
        for extra, feedback in (({}, self.root / ".fleet" / "feedback"),
                                ({"FLEET_FEEDBACK_DIR": str(configured)}, configured)):
            with self.subTest(extra=extra), mock.patch.dict(os.environ, extra):
                stdout = io.StringIO()
                with contextlib.redirect_stdout(stdout):
                    code = retro.main(["--input", str(source), "--until", at(8)])
                self.assertEqual(code, 0)
                record = feedback / "retro" / "engine-7d-2030-01-08.json"
                self.assertTrue(record.is_file())
                self.assertIn(f"record: {record}", stdout.getvalue())
        self.assertEqual(sorted(p.name for p in configured.iterdir()), ["retro"])

    def test_the_game_record_has_no_size_rows_of_this_checkout(self):
        with mock.patch.object(retro, "tree_listing",
                               side_effect=AssertionError("this checkout read for the game")):
            code, text, _ = self.run_main([pr(1, at(2), rounds(1))], at(8), "--repo", "game")
            self.assertEqual(code, 0)
            code, again, _ = self.run_main([pr(2, at(12), rounds(5, day=12))], at(15),
                                           "--repo", "game")
        self.assertEqual(code, 0)
        numbers = json.loads((self.out / "game-7d-2030-01-08.json").read_text())["numbers"]
        self.assertFalse({"instruction_kib", "fleet_tooling_kib"} & numbers.keys())
        for printed in (text, again):
            self.assertNotIn("KiB", printed)
        self.assertIn("WORSE blocking review rounds per merged PR: 5.0 (was 1.0)", again)

    def test_no_title_is_asked_for_kept_or_printed(self):
        for query in (retro.PR_QUERY, retro.TIMELINE_QUERY, retro.RED_ISSUES):
            self.assertIsNone(re.search(r"\b(title|body|bodyText|comments|reviews)\b", query))
        code, text, _ = self.run_main([{**pr(1, at(2), rounds(1)), "title": "outside text"}], at(8))
        self.assertEqual(code, 0)
        record = (self.out / "engine-7d-2030-01-08.json").read_text()
        self.assertNotIn("outside text", text + record)
        self.assertEqual(json.loads(record)["numbers"]["top_threads"],
                         [{"number": 1, "rounds": 1, "changed": 50}])

    def test_a_record_that_cannot_be_written_exits_1(self):
        self.out.write_text("a file where the directory should be")
        code, text, err = self.run_main([pr(1, at(2), rounds(1))], at(8))
        self.assertEqual(code, 1)
        self.assertIn("fleet-retro: no record written:", err)
        self.assertNotIn("record:", text)

    def test_other_period_lengths_and_later_records_are_not_the_previous_one(self):
        self.run_main([pr(1, at(2), rounds(1))], at(8), "--days", "3")
        self.run_main([pr(1, at(2), rounds(1))], at(20))
        (self.out / "engine-7d-2030-01-01.json").write_text("not json")
        code, text, _ = self.run_main([pr(2, at(10), rounds(4))], at(15))
        self.assertEqual(code, 0)
        self.assertNotIn("WORSE", text)
        self.assertIn("no earlier record", text)

    def test_an_unreadable_input_writes_no_record(self):
        source = self.root / "input.json"
        for text in ("not json", json.dumps({"prs": [{"number": 1}], "red_issues": []}),
                     json.dumps({"red_issues": []})):
            source.write_text(text)
            stderr = io.StringIO()
            with contextlib.redirect_stderr(stderr):
                code = retro.main(["--input", str(source), "--out", str(self.out),
                                   "--until", at(8)])
            self.assertEqual(code, 1)
            self.assertIn("no record written", stderr.getvalue())
        self.assertFalse(self.out.exists())

    def test_a_failed_github_read_writes_no_record(self):
        with mock.patch.object(retro, "fetch", side_effect=retro.ReadError("rate limited")):
            stderr = io.StringIO()
            with contextlib.redirect_stderr(stderr):
                code = retro.main(["--out", str(self.out), "--until", at(8)])
        self.assertEqual(code, 1)
        self.assertIn("rate limited", stderr.getvalue())
        self.assertFalse(self.out.exists())

    def test_until_with_an_offset_or_none_is_the_same_utc_moment(self):
        prs = [pr(1, at(8, 3), rounds(1)), pr(2, at(15, 3), rounds(2)), pr(3, at(15, 9))]
        records = []
        for spelling in ("2030-01-15T08:00:00Z", "2030-01-15T00:00:00-08:00",
                         "2030-01-15T17:00:00+09:00", "2030-01-15T08:00:00"):
            code, _, _ = self.run_main(prs, spelling)
            self.assertEqual(code, 0)
            path = self.out / "engine-7d-2030-01-15.json"
            records.append(json.loads(path.read_text()))
            path.unlink()
        self.assertEqual(records, [records[0]] * 4)
        self.assertEqual((records[0]["since"], records[0]["until"], records[0]["numbers"]["merged"],
                          records[0]["numbers"]["rounds"]),
                         ("2030-01-08T08:00:00Z", "2030-01-15T08:00:00Z", 1, 2))

    def test_until_that_is_not_a_time_is_refused(self):
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as raised:
            retro.main(["--until", "next tuesday"])
        self.assertEqual(raised.exception.code, 2)

    def test_days_below_one_is_refused(self):
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as raised:
            retro.main(["--days", "0"])
        self.assertEqual(raised.exception.code, 2)


if __name__ == "__main__":
    unittest.main()
