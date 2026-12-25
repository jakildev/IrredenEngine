"""Hermetic tests for fleet-pr-body-lint."""

import json
import os
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LINT = ROOT / "fleet-pr-body-lint"
ISSUE = 2563
GRAPHQL_REFUSAL = "GraphQL: API rate limit already exceeded for user ID 1.\n"
CRITERIA = [f"Criterion {number}" for number in range(1, 7)]
PLAN = "## Plan: fixture\n\n### Acceptance criteria\n\n" + "\n".join(
    f"{number}. {criterion}" for number, criterion in enumerate(CRITERIA, 1)
)


def owned(comments):
    """The rows as GitHub sends them for comments the owner wrote."""
    return [{"author_association": "OWNER", **row} for row in comments]


def snapshot(number=ISSUE, body="", comments=None, complete=True):
    return {
        "number": number,
        "title": "Fixture issue",
        "body": body,
        "comments": owned(comments if comments is not None else [{"body": PLAN}]),
        "comments_complete": complete,
    }


def evidence_body(rows=6, number=ISSUE, extra=""):
    data = "\n".join(
        f"| {index}. criterion | check {index} | observed {index} |" for index in range(1, rows + 1)
    )
    return (
        "## Summary\n\nFixture.\n\n## Acceptance evidence\n"
        "| Criterion | Check run | Observed |\n"
        "|---|---|---|\n"
        f"{data}\n{extra}\n\nCloses #{number}\n"
    )


class FleetPrBodyLintTests(unittest.TestCase):
    def run_lint(self, body, issue=None, args=None, env=None, issue_number=None):
        with tempfile.TemporaryDirectory() as temp:
            issue_data = issue or snapshot()
            issue_path = Path(temp) / "issue.json"
            issue_path.write_text(json.dumps(issue_data), encoding="utf-8")
            command = [
                str(LINT),
                str(issue_number or issue_data.get("number", ISSUE)),
                "--issue-json",
                str(issue_path),
                "--body-file",
                "-",
            ]
            command.extend(args or [])
            return subprocess.run(
                command,
                input=body,
                text=True,
                capture_output=True,
                env=env,
                check=False,
            )

    def test_historical_original_bodies_fail_and_amended_bodies_pass(self):
        # Offline snapshots of the decisive body shapes from:
        # Fixture A: a body whose evidence rows were amended after the original.
        # https://github.com/jakildev/IrredenEngine/pull/2898
        # Fixture B: a body amended within hours of the original.
        # https://github.com/jakildev/IrredenEngine/pull/2897
        for number in (2488, 2563):
            issue = snapshot(number=number)
            issue["comments"] = owned([{"body": PLAN}])
            result = self.run_lint(
                f"Claiming issue. Work in progress.\n\nCloses #{number}\n",
                issue=issue,
                args=["--repo", "engine"],
            )
            self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
            self.assertIn("required=6, present=0", result.stdout)

            amended = evidence_body(number=number).replace(
                "observed 2", "deferred: deviation explained; reviewer grades vocabulary"
            )
            result = self.run_lint(amended, issue=issue)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn("required=6, present=6", result.stdout)

    def test_public_text_finding_fails_before_publication(self):
        with tempfile.TemporaryDirectory() as temp:
            repo_map = Path(temp) / "repos.json"
            repo_map.write_text(json.dumps({"engine": "jakildev/IrredenEngine",
                                            "other": "secret/FakeRepo"}))
            env = os.environ.copy()
            env["FLEET_PUBLIC_TEXT_REPO_MAP"] = str(repo_map)
            result = self.run_lint(evidence_body(extra="other#77"), env=env)
        self.assertEqual(result.returncode, 1)
        self.assertIn("PUBLIC-TEXT foreign-repository-key line", result.stdout)

    def test_row_count_positive_fire_and_source_diagnostics(self):
        # Derived from fixture B: retain historical evidence rows 1, 3, and 4.
        result = self.run_lint(evidence_body(rows=3))
        self.assertEqual(result.returncode, 1)
        self.assertIn("required=6, present=3, shortfall=3", result.stdout)
        for criterion in CRITERIA:
            self.assertIn(criterion, result.stdout)
        self.assertEqual(self.run_lint(evidence_body()).returncode, 0)

    def test_criteria_list_forms_nested_continuations_and_single_paragraph(self):
        forms = [
            ("nested continuations", "1. one\n   - nested\n   continuation\n2. two", 2),
            ("indented continuation", "- one\n  continuation\n- two", 2),
            ("loose continuation", "- one\n\n  loose continuation\n- two", 2),
            ("task list", "- [x] one\n- [ ] two", 2),
            ("lead paragraph", "The list below is authoritative.\n\n1. one\n2. two", 2),
            ("single paragraph", "one criterion continued on one paragraph", 1),
        ]
        for name, block, expected in forms:
            with self.subTest(name=name):
                issue = snapshot(
                    comments=[{"body": f"## Plan\n\n### Acceptance criteria\n{block}"}]
                )
                result = self.run_lint(evidence_body(rows=expected), issue=issue)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertIn(f"required={expected}", result.stdout)

    def test_body_only_absent_and_empty_criteria(self):
        body_issue = snapshot(body="**Acceptance criteria**:\n- first\n- second", comments=[])
        self.assertEqual(self.run_lint(evidence_body(2), issue=body_issue).returncode, 0)
        no_criteria = snapshot(body="No acceptance field.", comments=[])
        self.assertIn(
            "no acceptance criteria", self.run_lint(evidence_body(0), issue=no_criteria).stdout
        )
        empty = snapshot(body="**Acceptance criteria**:", comments=[])
        self.assertEqual(self.run_lint(evidence_body(0), issue=empty).returncode, 2)

    def test_trailing_plan_note_is_ignored_but_prose_between_items_is_rejected(self):
        trailing_note = snapshot(
            comments=[
                {
                    "body": (
                        "## Plan\n\n### Acceptance criteria\n"
                        "- first\n- second\n\nExecutor note for post-merge verification."
                    )
                }
            ]
        )
        result = self.run_lint(evidence_body(2), issue=trailing_note)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("required=2, present=2", result.stdout)

        mixed = snapshot(
            comments=[
                {
                    "body": (
                        "## Plan\n\n### Acceptance criteria\n"
                        "- first\n\nunsupported second paragraph\n\n- second"
                    )
                }
            ]
        )
        self.assertEqual(self.run_lint(evidence_body(2), issue=mixed).returncode, 2)

    def test_suffixed_acceptance_heading_is_matched_and_review_heading_is_not(self):
        suffixed = snapshot(
            comments=[
                {
                    "body": (
                        "## Plan: fixture\n\n"
                        "### Acceptance criteria (phase-tagged; every gating criterion "
                        "implementer-executable)\n"
                        + "\n".join(
                            f"{number}. {criterion}"
                            for number, criterion in enumerate(CRITERIA, 1)
                        )
                    )
                }
            ]
        )
        result = self.run_lint(evidence_body(0), issue=suffixed)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("required=6, present=0", result.stdout)

        review_only = snapshot(
            comments=[
                {
                    "body": (
                        "## Plan: fixture\n\n### Acceptance criteria review\n"
                        "1. not a real criterion\n"
                    )
                }
            ]
        )
        self.assertIn(
            "no acceptance criteria", self.run_lint(evidence_body(0), issue=review_only).stdout
        )

    def test_body_heading_acceptance_criteria_is_matched_and_review_heading_is_not(self):
        heading_body = snapshot(
            body=(
                "## Context\n\nFixture context.\n\n## Acceptance criteria\n"
                + "\n".join(f"- {criterion}" for criterion in CRITERIA)
            ),
            comments=[],
        )
        result = self.run_lint(evidence_body(0), issue=heading_body)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("required=6, present=0", result.stdout)

        review_only = snapshot(
            body="## Acceptance criteria review\n- not a real criterion\n",
            comments=[],
        )
        self.assertIn(
            "no acceptance criteria", self.run_lint(evidence_body(0), issue=review_only).stdout
        )

        both_forms = snapshot(
            body=(
                "**Acceptance criteria**:\n- bold form only\n\n"
                "## Acceptance criteria\n- heading form, should be ignored\n"
            ),
            comments=[],
        )
        result = self.run_lint(evidence_body(0), issue=both_forms)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("required=1, present=0", result.stdout)
        self.assertIn("bold form only", result.stdout)

    def test_bold_field_alone_on_its_line_is_a_marker(self):
        for trailing in ("", "  "):
            with self.subTest(trailing=trailing):
                issue = snapshot(
                    body=(
                        f"**Acceptance criteria**{trailing}\n\n1. first\n2. second\n\n"
                        "**Gotchas**\n\n- not a criterion\n"
                    ),
                    comments=[],
                )
                result = self.run_lint(evidence_body(0), issue=issue)
                self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
                self.assertIn("required=2, present=0", result.stdout)
                result = self.run_lint(evidence_body(2), issue=issue)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertIn("required=2, present=2", result.stdout)

    def test_bold_phrase_without_colon_is_prose_not_a_marker(self):
        # A hard-wrapped sentence can place "**Acceptance criteria**" at the
        # start of a physical line with no colon following — prose, not the
        # `**Acceptance criteria**:` field marker.
        wrapped_prose = snapshot(
            body=(
                "## Context\n\nThe field is named\n"
                "**Acceptance criteria** without specifying bold-vs-heading in "
                "the template.\n"
            ),
            comments=[],
        )
        self.assertIn(
            "no acceptance criteria",
            self.run_lint(evidence_body(0), issue=wrapped_prose).stdout,
        )

        prose_then_heading = snapshot(
            body=(
                "## Context\n\nThe field is named\n"
                "**Acceptance criteria** without specifying bold-vs-heading.\n\n"
                "## Acceptance criteria\n" + "\n".join(f"- {c}" for c in CRITERIA)
            ),
            comments=[],
        )
        result = self.run_lint(evidence_body(0), issue=prose_then_heading)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("required=6, present=0", result.stdout)

    def test_superseded_plan_without_acceptance_section_keeps_earlier_criteria(self):
        comments = [
            {"body": PLAN},
            {"body": "## Plan: revision 2\n\n### Approach\nRevised approach text."},
        ]
        result = self.run_lint(evidence_body(0), issue=snapshot(comments=comments))
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("required=6, present=0", result.stdout)

    def test_replan_review_and_corrections_follow_thread_authority(self):
        comments = [
            {"body": "## Plan\n\n### Acceptance criteria\n1. obsolete"},
            {"body": PLAN},
            {"body": "## Plan review — sound\n\n### Acceptance criteria\n1. fake"},
            {"body": "## Plan corrections\n\nCorrected `some/path`."},
        ]
        result = self.run_lint(evidence_body(6), issue=snapshot(comments=comments))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("required=6", result.stdout)
        self.assertIn(
            "present=3", self.run_lint(evidence_body(3), issue=snapshot(comments=comments)).stdout
        )

        comments.append(
            {"body": "## Plan corrections\n\n### Acceptance criteria\n1. a\n2. b\n3. c"}
        )
        self.assertIn(
            "required=3", self.run_lint(evidence_body(3), issue=snapshot(comments=comments)).stdout
        )
        comments.extend(
            [
                {"body": "## Plan corrections\n\nOnly a measurement changed."},
                {"body": "## Plan corrections\n\n### Acceptance criteria\n- a\n- b\n- c\n- d"},
            ]
        )
        result = self.run_lint(evidence_body(3), issue=snapshot(comments=comments))
        self.assertEqual(result.returncode, 1)
        self.assertIn("required=4", result.stdout)

        comments.append({"body": "## Plan corrections\n\n### Acceptance criteria\n"})
        self.assertEqual(
            self.run_lint(evidence_body(4), issue=snapshot(comments=comments)).returncode, 2
        )

    def test_plan_correction_supersedes_an_invalid_original_plan(self):
        comments = [
            {
                "body": (
                    "## Plan\n\n### Acceptance criteria\n\n"
                    "| Criterion | Validator |\n|---|---|\n| first | test |\n\n"
                    "This trailing prose makes the original structure invalid."
                )
            },
            {
                "body": (
                    "## Plan corrections\n\n### Acceptance criteria\n"
                    "- first\n- second"
                )
            },
        ]
        result = self.run_lint(evidence_body(2), issue=snapshot(comments=comments))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("source=plan correction", result.stdout)

    def test_ignored_regions_crlf_escaped_pipes_and_table_controls(self):
        fake = (
            "> Closes #2563\r\n```\r\nCloses #2563\r\n## Acceptance evidence\r\n"
            "| Criterion | Check | Observed |\r\n|---|---|---|\r\n| fake | x | y |\r\n```\r\n"
            "<!-- Closes #2563 -->\r\n"
        )
        self.assertIn("no standalone Closes", self.run_lint(fake).stdout)
        body = evidence_body(6).replace("criterion |", r"criterion \| detail |")
        self.assertEqual(self.run_lint(body.replace("\n", "\r\n")).returncode, 0)

    def test_multiple_closing_issues_require_scoped_tables(self):
        body = evidence_body(6) + "\nCloses #2488\n"
        self.assertEqual(self.run_lint(body).returncode, 1)
        rows = "\n".join(f"| c{i} | run | seen |" for i in range(6))
        scoped = (
            "## Acceptance evidence\n\n### Issue #2563\n"
            "| Criterion | Grade | Evidence |\n|:---|:---:|---:|\n"
            f"{rows}\n\n### Issue #2488\n| Criterion | Check | Observed |\n|---|---|---|\n"
            "| other | run | seen |\n\nCloses #2563\nCloses #2488\n"
        )
        self.assertEqual(self.run_lint(scoped).returncode, 0)

    def test_cached_json_validation_and_no_network(self):
        with tempfile.TemporaryDirectory() as temp:
            marker = Path(temp) / "network-called"
            gh = Path(temp) / "gh"
            gh.write_text(f"#!/bin/sh\ntouch '{marker}'\nexit 99\n", encoding="utf-8")
            gh.chmod(gh.stat().st_mode | stat.S_IXUSR)
            env = os.environ.copy()
            env["PATH"] = f"{temp}:{env['PATH']}"
            result = self.run_lint(evidence_body(), env=env)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertFalse(marker.exists())

        broken_cases = (
            (snapshot(number=1), ISSUE),
            (snapshot(complete=False), None),
            ({"number": ISSUE}, None),
        )
        for broken, issue_number in broken_cases:
            self.assertEqual(
                self.run_lint(evidence_body(), issue=broken, issue_number=issue_number).returncode,
                2,
            )

    def stub_gh_env(self, temp, reply):
        """Install a `gh` stub that models only `gh api repos/<slug>/issues/<N>`."""
        gh = Path(temp) / "gh"
        route = f"repos/jakildev/IrredenEngine/issues/{ISSUE}"
        gh.write_text(
            "#!/usr/bin/env python3\n"
            "import sys\n"
            f"if sys.argv[1:] == ['api', {route!r}]:\n"
            f"    print({json.dumps(reply)!r})\n"
            "else:\n"
            "    sys.stderr.write('stub: unmodelled call ' + ' '.join(sys.argv[1:]) + '\\n')\n"
            "    raise SystemExit(2)\n",
            encoding="utf-8",
        )
        gh.chmod(gh.stat().st_mode | stat.S_IXUSR)
        env = os.environ.copy()
        env["PATH"] = f"{temp}:{env['PATH']}"
        return env

    def test_missing_body_file_exits_two_without_reading_stdin(self):
        # An open pipe the test never writes or closes: a stdin read would hang.
        process = subprocess.Popen(
            [str(LINT), str(ISSUE)],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        try:
            _stdout, stderr = process.communicate(timeout=10)
        except subprocess.TimeoutExpired:
            process.kill()
            process.communicate()
            self.fail("lint blocked reading stdin without --body-file")
        finally:
            process.stdin.close()
        self.assertEqual(process.returncode, 2, stderr)
        self.assertIn("--body-file", stderr)

    def test_body_file_dash_reads_stdin_and_rejects_an_empty_body(self):
        self.assertEqual(self.run_lint(evidence_body()).returncode, 0)
        for empty in ("", "\n  \n"):
            result = self.run_lint(empty)
            self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
            self.assertIn("empty", result.stderr)

    def test_body_file_path_reads_the_file(self):
        with tempfile.TemporaryDirectory() as temp:
            body_path = Path(temp) / "body.md"
            body_path.write_text(evidence_body(), encoding="utf-8")
            issue_path = Path(temp) / "issue.json"
            issue_path.write_text(json.dumps(snapshot()), encoding="utf-8")
            result = subprocess.run(
                [
                    str(LINT),
                    str(ISSUE),
                    "--issue-json",
                    str(issue_path),
                    "--body-file",
                    str(body_path),
                ],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_pr_number_is_rejected_naming_the_closing_issue(self):
        pr_reply = {"number": ISSUE, "title": "x", "body": "", "pull_request": {"url": "u"}}
        with tempfile.TemporaryDirectory() as temp:
            env = self.stub_gh_env(temp, pr_reply)
            # The PR number is not among the body's Closes lines: the SKIP arm.
            skipped = subprocess.run(
                [str(LINT), str(ISSUE), "--body-file", "-"],
                input=evidence_body(number=4071),
                text=True,
                capture_output=True,
                env=env,
                check=False,
            )
            self.assertEqual(skipped.returncode, 2, skipped.stdout + skipped.stderr)
            self.assertIn(f"#{ISSUE} is a pull request, not an issue", skipped.stderr)
            self.assertIn("#4071", skipped.stderr)
            self.assertNotIn("SKIP", skipped.stdout)
            # A PR whose number a Closes line also names is rejected on the normal path.
            normal = subprocess.run(
                [str(LINT), str(ISSUE), "--body-file", "-"],
                input=evidence_body(),
                text=True,
                capture_output=True,
                env=env,
                check=False,
            )
            self.assertEqual(normal.returncode, 2, normal.stdout + normal.stderr)
            self.assertIn("is a pull request", normal.stderr)

    def test_issue_without_a_closes_line_still_skips(self):
        issue_reply = {"number": ISSUE, "title": "x", "body": ""}
        with tempfile.TemporaryDirectory() as temp:
            env = self.stub_gh_env(temp, issue_reply)
            result = subprocess.run(
                [str(LINT), str(ISSUE), "--body-file", "-"],
                input=evidence_body(number=4071),
                text=True,
                capture_output=True,
                env=env,
                check=False,
            )
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn(f"SKIP #{ISSUE}: no standalone Closes line", result.stdout)

    def test_skip_arm_stays_fail_open_when_the_detection_fetch_fails(self):
        with tempfile.TemporaryDirectory() as temp:
            gh = Path(temp) / "gh"
            gh.write_text("#!/bin/sh\nexit 1\n", encoding="utf-8")
            gh.chmod(gh.stat().st_mode | stat.S_IXUSR)
            env = os.environ.copy()
            env["PATH"] = f"{temp}:{env['PATH']}"
            result = subprocess.run(
                [str(LINT), str(ISSUE), "--body-file", "-"],
                input=evidence_body(number=4071),
                text=True,
                capture_output=True,
                env=env,
                check=False,
            )
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn("SKIP", result.stdout)

    def test_gh_stub_rejects_an_unmodelled_endpoint(self):
        # Fidelity: the stub answers only the issues route a PR-number check uses.
        with tempfile.TemporaryDirectory() as temp:
            env = self.stub_gh_env(temp, {"number": ISSUE})
            result = subprocess.run(
                ["gh", "api", "--paginate", "--slurp", "x"],
                capture_output=True,
                text=True,
                env=env,
                check=False,
            )
            self.assertEqual(result.returncode, 2)

    def test_evidence_header_is_recognised_by_position_not_by_cell_text(self):
        issue = snapshot(comments=[{"body": "## Plan\n\n### Acceptance criteria\n- a\n- b"}])
        numbered = (
            "## Acceptance evidence\n"
            "| # | Criterion | Check |\n|---|---|---|\n"
            "| 1 | a | run |\n| 2 | b | run |\n\nCloses #2563\n"
        )
        result = self.run_lint(numbered, issue=issue)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("present=2", result.stdout)
        renamed = numbered.replace("Criterion", "Requirement").replace("| # |", "| Item |")
        self.assertIn("present=2", self.run_lint(renamed, issue=issue).stdout)
        headerless = "## Acceptance evidence\n| x | y |\n\n| a | b |\n\nCloses #2563\n"
        self.assertIn("present=0", self.run_lint(headerless, issue=issue).stdout)
        # Rows before any separator never count.
        before = (
            "## Acceptance evidence\n| stray | row |\n| Criterion | Check |\n"
            "|---|---|\n| 1 | a |\n\nCloses #2563\n"
        )
        self.assertIn("present=1", self.run_lint(before, issue=issue).stdout)

    def test_lint_source_has_no_literal_criterion_header_match(self):
        source = LINT.read_text(encoding="utf-8")
        self.assertNotIn('== "criterion"', source)

    def run_live_fetch(self, issue_reply, comment_pages=None):
        """Run the live fetch against a stub whose GraphQL `issue view` is refused.

        Returns (result, snapshot or None, recorded gh calls).
        """
        with tempfile.TemporaryDirectory() as temp:
            temp_path = Path(temp)
            calls = temp_path / "calls"
            gh = temp_path / "gh"
            late_plan = json.dumps(
                comment_pages or [owned([{"body": "ordinary"}]), owned([{"body": PLAN}])])
            issue_route = f"repos/jakildev/IrredenEngine/issues/{ISSUE}"
            gh.write_text(
                "#!/usr/bin/env python3\n"
                "import json, pathlib, sys\n"
                f"pathlib.Path({str(calls)!r}).open('a').write(' '.join(sys.argv[1:]) + '\\n')\n"
                "if sys.argv[1:3] == ['issue', 'view']:\n"
                f"    sys.stderr.write({GRAPHQL_REFUSAL!r})\n"
                "    raise SystemExit(1)\n"
                f"elif sys.argv[1:] == ['api', {issue_route!r}]:\n"
                f"    print({json.dumps(issue_reply)!r})\n"
                "elif sys.argv[1:3] == ['api', '--paginate']:\n"
                f"    print({late_plan!r})\n"
                "else:\n"
                "    raise SystemExit(2)\n",
                encoding="utf-8",
            )
            gh.chmod(gh.stat().st_mode | stat.S_IXUSR)
            env = os.environ.copy()
            env["PATH"] = f"{temp}:{env['PATH']}"
            result = subprocess.run(
                [
                    str(LINT),
                    str(ISSUE),
                    "--body-file",
                    "-",
                    "--write-issue-json",
                    str(temp_path / "snapshot.json"),
                ],
                input=evidence_body(),
                text=True,
                capture_output=True,
                env=env,
                check=False,
            )
            snapshot_path = temp_path / "snapshot.json"
            written = (
                json.loads(snapshot_path.read_text(encoding="utf-8"))
                if snapshot_path.exists()
                else None
            )
            return result, written, calls.read_text(encoding="utf-8")

    def test_live_fetch_paginates_and_matches_cached_mode(self):
        rest_issue = {"number": ISSUE, "title": "x", "body": "", "node_id": "I_x",
                      "author_association": "OWNER"}
        result, written, call_text = self.run_live_fetch(rest_issue)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("required=6, present=6", result.stdout)
        self.assertTrue(written["comments_complete"])
        self.assertEqual(len(written["comments"]), 2)
        self.assertEqual(
            {key: written[key] for key in ("number", "title", "body")},
            {"number": ISSUE, "title": "x", "body": ""},
        )
        self.assertIn(f"api repos/jakildev/IrredenEngine/issues/{ISSUE}\n", call_text)
        self.assertNotIn("issue view", call_text)
        self.assertIn("api --paginate --slurp", call_text)
        self.assertIn("per_page=100", call_text)

    def test_live_snapshot_stores_no_outside_title_body_or_comment(self):
        outside = {"user": {"login": "someone-else", "type": "User"},
                   "author_association": "NONE"}
        owner = {"user": {"login": "jakildev", "type": "User"}, "author_association": "OWNER"}
        result, written, _calls = self.run_live_fetch(
            dict(outside, number=ISSUE, title="OUTSIDE-TITLE", body="OUTSIDE-BODY"),
            [[dict(outside, body="OUTSIDE-COMMENT")], [dict(owner, body=PLAN)]],
        )
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((written["title"], written["body"]), ("(withheld)", ""))
        self.assertEqual([row["body"] for row in written["comments"]], [PLAN])
        self.assertNotIn("OUTSIDE-", json.dumps(written))

    def test_live_snapshot_keeps_an_insiders_title_and_comments(self):
        owner = {"user": {"login": "jakildev", "type": "User"}, "author_association": "OWNER"}
        _result, written, _calls = self.run_live_fetch(
            dict(owner, number=ISSUE, title="ours", body="our body"),
            [[dict(owner, body="a note")], [dict(owner, body=PLAN)]],
        )
        self.assertEqual((written["title"], written["body"]), ("ours", "our body"))
        self.assertEqual(len(written["comments"]), 2)

    def test_live_snapshot_withholds_what_names_no_association(self):
        _result, written, _calls = self.run_live_fetch(
            {"number": ISSUE, "title": "UNSETTLED-TITLE", "body": "UNSETTLED-BODY"},
            [[{"body": "UNSETTLED-COMMENT"}], owned([{"body": PLAN}])],
        )
        self.assertEqual((written["title"], written["body"]), ("(withheld)", ""))
        self.assertNotIn("UNSETTLED-", json.dumps(written))

    def test_live_fetch_maps_a_null_rest_body_to_empty(self):
        result, written, _calls = self.run_live_fetch({"number": ISSUE, "title": "x", "body": None})
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(written["body"], "")

    def test_live_fetch_failure_is_exit_two(self):
        with tempfile.TemporaryDirectory() as temp:
            gh = Path(temp) / "gh"
            gh.write_text("#!/bin/sh\nexit 1\n", encoding="utf-8")
            gh.chmod(gh.stat().st_mode | stat.S_IXUSR)
            env = os.environ.copy()
            env["PATH"] = f"{temp}:{env['PATH']}"
            result = subprocess.run(
                [str(LINT), str(ISSUE), "--body-file", "-"],
                input=evidence_body(),
                text=True,
                capture_output=True,
                env=env,
                check=False,
            )
            self.assertEqual(result.returncode, 2)
            self.assertIn("GitHub issue fetch failed", result.stderr)

    def test_documented_gate_controls_both_publication_paths_and_corrections(self):
        flow = (ROOT.parents[1] / "docs/agents/skills/commit-and-push.md").read_text(
            encoding="utf-8"
        )
        procedure = (
            ROOT.parents[1] / ".claude/skills/commit-and-push/procedures/stackable-on.md"
        ).read_text(encoding="utf-8")
        gate = flow.split("### 8a.", 1)[1].split("```bash\n", 1)[1].split("```", 1)[0]
        gate = gate.replace('"<N from the drafted body>"', str(ISSUE)).replace(
            "--repo <repo>", "--repo engine"
        )
        publish = procedure.split("## Open (or reconcile)", 1)[1].split("```bash\n", 1)[1]
        publish = publish.split("```", 1)[0].replace("<claude|codex>", "codex")

        correction_cases = {
            "non-acceptance": (
                [{"body": PLAN}, {"body": "## Plan corrections\n\nPath only."}],
                6,
                True,
            ),
            "complete-replacement": (
                [
                    {"body": PLAN},
                    {
                        "body": (
                            "## Plan corrections\n\n### Acceptance criteria\n"
                            "1. a\n2. b\n3. c"
                        )
                    },
                ],
                3,
                True,
            ),
            "replacement-shortfall": (
                [
                    {"body": PLAN},
                    {
                        "body": (
                            "## Plan corrections\n\n### Acceptance criteria\n"
                            "1. a\n2. b\n3. c\n4. d"
                        )
                    },
                ],
                3,
                False,
            ),
            "empty-replacement": (
                [{"body": PLAN}, {"body": "## Plan corrections\n\n### Acceptance criteria\n"}],
                6,
                False,
            ),
        }
        for name, (comments, rows, should_publish) in correction_cases.items():
            for existing in (False, True):
                with self.subTest(case=name, path="edit" if existing else "create"):
                    self.run_documented_publication(
                        gate, publish, comments, rows, existing, should_publish
                    )

    def run_documented_publication(
        self, gate, publish, comments, rows, existing, should_publish
    ):
        with tempfile.TemporaryDirectory() as temp:
            temp_path = Path(temp)
            bin_path = temp_path / "bin"
            bin_path.mkdir()
            (temp_path / ".pr-body.md").write_text(evidence_body(rows), encoding="utf-8")
            pages = json.dumps([owned(comments)])
            (temp_path / "comments.json").write_text(pages, encoding="utf-8")

            lint_link = bin_path / "fleet-pr-body-lint"
            lint_link.symlink_to(LINT)
            gh = bin_path / "gh"
            gh.write_text(
                "#!/usr/bin/env python3\n"
                "import json, os, pathlib, sys\n"
                "args = sys.argv[1:]\n"
                "if args[:2] == ['issue', 'view']:\n"
                f"    sys.stderr.write({GRAPHQL_REFUSAL!r})\n"
                "    raise SystemExit(1)\n"
                "elif args == ['api', 'repos/jakildev/IrredenEngine/issues/2563']:\n"
                "    print(json.dumps({'number': 2563, 'title': 'Fixture issue', 'body': None}))\n"
                "elif args[:1] == ['api']:\n"
                "    expected = ['api', '--paginate', '--slurp', "
                "'repos/jakildev/IrredenEngine/issues/2563/comments?per_page=100']\n"
                "    if args != expected: raise SystemExit(91)\n"
                "    print(pathlib.Path(os.environ['COMMENTS']).read_text())\n"
                "elif args[:2] == ['pr', 'list']:\n"
                "    expected = ['pr', 'list', '--head', 'codex/example', '--state', "
                "'open', '--json', 'url', '-q', '.[0].url']\n"
                "    if args != expected:\n"
                "        raise SystemExit(92)\n"
                "    if os.environ['EXISTING'] == '1': print('https://example.test/pull/1')\n"
                "elif args[:2] == ['pr', 'edit']:\n"
                "    expected = ['pr', 'edit', 'https://example.test/pull/1', '--base', "
                "'master', '--add-label', 'fleet:author-codex', '--body-file', '.pr-body.md']\n"
                "    if args != expected: raise SystemExit(93)\n"
                "    pathlib.Path(os.environ['MARKER']).write_text('edit')\n"
                "elif args[:2] == ['pr', 'create']:\n"
                "    expected = ['pr', 'create', '--base', 'master', '--label', "
                "'fleet:wip', '--label', 'fleet:author-codex', '--title', "
                "'<scope>: <title> (#<N>)', '--body-file', '.pr-body.md']\n"
                "    if args != expected: raise SystemExit(94)\n"
                "    pathlib.Path(os.environ['MARKER']).write_text('create')\n"
                "else:\n"
                "    raise SystemExit(95)\n",
                encoding="utf-8",
            )
            jq = bin_path / "jq"
            jq.write_text(
                "#!/usr/bin/env python3\n"
                "import json, sys\n"
                "if sys.argv[1:] != ['-r', '.title', '.issue-2563.json']: raise SystemExit(96)\n"
                "print(json.load(open(sys.argv[-1]))['title'])\n",
                encoding="utf-8",
            )
            git = bin_path / "git"
            git.write_text(
                "#!/bin/sh\n"
                "[ \"$*\" = 'branch --show-current' ] || exit 97\n"
                "printf 'codex/example\\n'\n",
                encoding="utf-8",
            )
            for executable in (gh, jq, git):
                executable.chmod(executable.stat().st_mode | stat.S_IXUSR)

            marker = temp_path / "published"
            env = os.environ.copy()
            env.update(
                {
                    "PATH": f"{bin_path}:{env['PATH']}",
                    "COMMENTS": str(temp_path / "comments.json"),
                    "EXISTING": "1" if existing else "0",
                    "MARKER": str(marker),
                }
            )
            script = "set -e\nbase=master\n" + gate + publish
            result = subprocess.run(
                [shutil.which("bash") or "bash", "-c", script],
                cwd=temp_path,
                capture_output=True,
                text=True,
                timeout=10,
                env=env,
                check=False,
            )
            self.assertEqual(marker.exists(), should_publish, result.stdout + result.stderr)
            if should_publish:
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertEqual(marker.read_text(), "edit" if existing else "create")
            else:
                self.assertIn(result.returncode, (1, 2), result.stdout + result.stderr)


if __name__ == "__main__":
    if not LINT.is_file():
        print(f"SKIP: subject under test missing at {LINT}", file=sys.stderr)
        sys.exit(3)
    unittest.main()
