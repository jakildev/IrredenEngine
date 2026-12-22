#!/usr/bin/env python3
"""Every read of text an outside account can write is on a list.

Anyone can open an issue, comment on a thread and submit a review, so a fleet
tool that fetches an issue's title or body, a comment or a review settles who
wrote it first (`fleet_trust.py`; the fleet tooling contracts, under "Text
from outside accounts"). This suite finds those fetches in the source
of every tool under `scripts/fleet/` and compares them with `READS`: the
number of fetches per file and how each is screened.

A new fetch changes a count and fails here. Settle its author, then update the
entry. The detector reads source text, so it proves that a read was looked at,
not that its guard is right: each guard has its own suite.
"""
import re
import subprocess
import unittest
from pathlib import Path

FLEET = Path(__file__).resolve().parent.parent
ROOT = FLEET.parent.parent

# `--json` followed by its field list, in a shell word or an argv list.
JSON_LIST = re.compile(r"""--json["',\s=]+["']?([A-Za-z]+(?:,[A-Za-z]+)*)""")
# `issue view` or `issue list`, likewise in either spelling.
ISSUE_CALL = re.compile(r"""\bissue["',\s]+(?:view|list)\b""")
# A named field list a tool passes to `--json` out of line.
FIELDS_CONSTANT = re.compile(r"""\b[A-Z_]*ISSUE[A-Z_]*FIELDS\s*=\s*["']([A-Za-z,]+)["']""")
# The REST thread reads: an issue's comments or timeline, a pull request's
# reviews or inline comments.
REST_THREAD = re.compile(
    r"""issues/[^\s"'<]*?(?:comments|timeline)\b|pulls/[^\s"'<]*?(?:reviews|comments)\b""")
# A comment being posted, not read.
REST_WRITE = re.compile(r"""body=|["']body["']\s*:|\bPOST\b""")

THREAD_FIELDS = {"comments", "reviews", "latestReviews"}
ISSUE_TEXT_FIELDS = {"title", "body"}
SKIPPED_SUFFIXES = (".md", ".json", ".sample", ".txt")

# file -> (fetches the detector finds, how the author of each is settled)
READS = {
    "fleet-automerge": (
        1, "comment_present counts a marker only from the fleet's accounts (from_fleet)"),
    "fleet-claim": (
        3, "fetch_issue_info and reservation-role refuse a body no trusted account "
           "wrote; the plan census selects on authorAssociation"),
    "fleet-decisions": (
        1, "withhold_listing keeps the row and withholds an outside title and body"),
    "fleet-dispatcher": (
        2, "hands the comments and the timeline to fleet_completion.py, which counts "
           "a decline only from_fleet and no bystander's event as progress"),
    "fleet-epic-status": (2, "screen_issue on the umbrella; insider_rows on its comments"),
    "fleet-issue": (
        3, "view screens the thread (screen_thread); set-field refuses an issue no "
           "trusted account opened; ledger reads only is_steward_ledger rows"),
    "fleet-migrate-plan-files": (1, "is_steward_ledger and from_fleet"),
    "fleet-nit-close-for-pr": (1, "acts only on an issue the owner or a bot opened"),
    "fleet-perf-capture": (1, "existing_comments keeps only from_fleet rows"),
    "fleet-plan-lint": (
        1, "insider_rows on the comments; the title counts only from the owner or a bot"),
    "fleet-pr": (1, "view and comments screen the thread (screen_thread)"),
    "fleet-pr-body-lint": (
        1, "the snapshot keeps insider_rows only, beside a title and body withheld "
           "unless rest_trusted"),
    "fleet-pr-overlap": (1, "screen_issue before the Blocked-by line is read"),
    "fleet-queue-backfill-model-labels": (
        1, "labels only an issue the owner or a bot opened"),
    "fleet-queue-ingest": (
        3, "insider_rows on the plan comments; both views take their numbers from "
           "the scout's projection, which holds no outside account's issue"),
    "fleet-queue-list": (1, "drops an outside account's issue (unvouched_rows)"),
    "fleet-render-watch": (1, "the tracker lookup requires author_trusted"),
    "fleet-review-verdict": (
        2, "one path in two spellings; the reviews go to fleet_review_replay.py, "
           "which passes over a review no insider wrote"),
    "fleet-state-scout": (
        4, "screens each thread before caching it (_screen_cached_thread); the issue "
           "lists pass through _drop_outside_issues"),
    "fleet-survey": (
        1, "withhold_listing keeps the row and withholds an outside title and body"),
    "fleet-triage-sweep": (
        2, "lists, stamps and applies only what author_trusted opened; a Triage "
           "comment counts only from the fleet's accounts"),
    "fleet-validate-stack": (2, "screen_issue on a named child and on the umbrella"),
    "fleet_checks_red.py": (1, "routed_heads and inherited_reported keep from_fleet rows"),
    "fleet_close_delivered.py": (
        1, "the title goes into the ledger of an issue the scout's screened task "
           "list named; no role reads it back"),
    "fleet_gh_fallback.py": (
        1, "a transport: it serves only the comment census, and projects the "
           "association that census selects on"),
    "fleet_master_ci.py": (1, "tracker comments keep from_fleet rows"),
    "fleet_trust.py": (2, "screen_thread's own reads of the REST rows that settle a thread"),
    "fleet_validate_stack.py": (
        1, "discover_children leaves out an outside account's issue (unvouched_rows)"),
}


def code_only(text):
    """`text` with each whole-line `#` comment blanked, line numbers kept."""
    return "\n".join("" if line.lstrip().startswith("#") else line
                     for line in text.split("\n"))


def fetches(text):
    """Line numbers of the fetches of outside-writable text in `text`."""
    text = code_only(text)
    found = []

    def line_of(offset):
        return text.count("\n", 0, offset) + 1

    for match in JSON_LIST.finditer(text):
        fields = set(match.group(1).split(","))
        issue_call = ISSUE_CALL.search(text[max(0, match.start() - 300):match.start()])
        if fields & THREAD_FIELDS or (fields & ISSUE_TEXT_FIELDS and issue_call):
            found.append(line_of(match.start()))
    for match in FIELDS_CONSTANT.finditer(text):
        if set(match.group(1).split(",")) & (THREAD_FIELDS | ISSUE_TEXT_FIELDS):
            found.append(line_of(match.start()))
    for match in REST_THREAD.finditer(text):
        nearby = text[max(0, match.start() - 60):match.end() + 160]
        if not REST_WRITE.search(nearby):
            found.append(line_of(match.start()))
    return sorted(found)


def tool_sources():
    listed = subprocess.run(
        ["git", "-C", str(ROOT), "ls-files", "scripts/fleet"],
        capture_output=True, text=True, check=True).stdout.split("\n")
    for rel in filter(None, listed):
        path = ROOT / rel
        if "/tests/" in rel or rel.endswith(SKIPPED_SUFFIXES) or not path.is_file():
            continue
        try:
            yield path.name, path.read_text(encoding="utf-8")
        except UnicodeDecodeError:
            continue


class Detector(unittest.TestCase):
    def test_a_json_read_of_issue_text_or_a_thread_is_found(self):
        self.assertEqual(fetches('gh issue view "$n" --repo "$r" \\\n  --json state,body\n'), [2])
        self.assertEqual(fetches('["issue", "list", "--json", "number,title"]\n'), [1])
        self.assertEqual(fetches('gh pr view 7 --json comments,reviews\n'), [1])
        self.assertEqual(fetches('ISSUE_FIELDS = "number,body,author"\n'), [1])

    def test_a_rest_thread_read_is_found(self):
        self.assertEqual(fetches('gh api "repos/$slug/issues/$n/comments?per_page=100"\n'), [1])
        self.assertEqual(fetches('reader(f"pulls/{number}/reviews")\n'), [1])
        self.assertEqual(fetches('gh api "repos/$slug/issues/$n/timeline"\n'), [1])

    def test_what_reads_no_outside_text_is_not_found(self):
        for source in (
            'gh issue view "$n" --json state,labels\n',
            'gh pr view 7 --json title,body,headRefName\n',
            'gh api "repos/$slug/issues/$n/comments" -f "body=$text"\n',
            'gh api -X POST "repos/$slug/issues/$n/comments"\n',
            '# gh issue view "$n" --json body\n',
            'help="REST pulls/<N>/reviews JSON"\n',
        ):
            self.assertEqual(fetches(source), [], source)


class EveryReadIsListed(unittest.TestCase):
    def test_the_fetches_in_each_tool_match_the_list(self):
        found = {name: fetches(text) for name, text in tool_sources()}
        found = {name: lines for name, lines in found.items() if lines}
        self.assertGreater(len(found), 20, "the walk found too few tools to mean anything")
        wrong = []
        for name in sorted(found.keys() | READS.keys()):
            want = READS.get(name, (0, ""))[0]
            lines = found.get(name, [])
            if len(lines) != want:
                wrong.append(f"{name}: {len(lines)} fetch(es) at line(s) {lines}, "
                             f"READS says {want}")
        self.assertEqual(
            wrong, [],
            "a read of an issue's text, a comment or a review was added or removed. "
            "Settle its author through fleet_trust.py, then update READS:\n  "
            + "\n  ".join(wrong))

    def test_each_entry_says_how_the_author_is_settled(self):
        for name, (count, how) in READS.items():
            self.assertGreater(count, 0, name)
            self.assertTrue(how.strip(), name)


if __name__ == "__main__":
    unittest.main()
