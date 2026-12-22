#!/usr/bin/env python3
"""Every read of text an outside account can write is on a list.

Anyone can open an issue, comment on a thread and submit a review, so a fleet
tool that fetches an issue's title or body, a comment or a review settles who
wrote it first (`fleet_trust.py`; the fleet tooling contracts, under "Text
from outside accounts"). This suite finds those fetches in the source
of every tool under `scripts/fleet/` and compares them with `READS`: the
number of fetches per file and how each is screened.

A new fetch changes a count and fails here. Settle its author, then update the
entry. A `--json` field list held in a variable is looked up in the same file,
and one the file does not settle counts as a fetch. The detector reads source
text, so it proves that a read was looked at, not that its guard is right: each
guard has its own suite.
"""
import re
import subprocess
import unittest
from pathlib import Path

FLEET = Path(__file__).resolve().parent.parent
ROOT = FLEET.parent.parent

# `--json`, with the quote that closes it when it is an argv element.
JSON_FLAG = re.compile(r"""--json\b(?!-)(["']?)""")
# The value after it in a shell command: one word, quoted or bare.
SHELL_WORD = re.compile(r"""[\s=\\]+("[^"]*"|'[^']*'|[^\s"']+)""")
PY_STRING = re.compile(r"""[rbfRBF]{0,2}("[^"]*"|'[^']*')""")
# A value a field list takes from elsewhere: `$NAME`, `${NAME}`, `{name}`,
# `$(command)`, `%s`.
REFERENCE = re.compile(r"""\$\{?(\w+)[^}\s"',]*\}?|\{(\w+)[^}]*\}|\$\(|%s""")
# The object of the `gh` call a `--json` belongs to: `issue view`, `pr list`.
GH_CALL = re.compile(r"""\b(\w+)[\]})"',\s]+(?:view|list|checks|status)\b""")
# The REST thread reads: an issue's comments or timeline, a pull request's
# reviews or inline comments.
REST_THREAD = re.compile(
    r"""issues/[^\s"'<]*?(?:comments|timeline)\b|pulls/[^\s"'<]*?(?:reviews|comments)\b""")
# A comment being posted, not read.
REST_WRITE = re.compile(r"""body=|["']body["']\s*:|\bPOST\b""")

THREAD_FIELDS = {"comments", "reviews", "latestReviews"}
ISSUE_TEXT_FIELDS = {"title", "body"}
# A field list this suite cannot read from the source. It counts as a fetch.
UNKNOWN = "?"
SKIPPED_SUFFIXES = (".md", ".json", ".sample", ".txt")

# file -> (fetches the detector finds, how the author of each is settled)
READS = {
    "fleet-automerge": (
        2, "approval provenance counts only a lane account's review; comment_present "
           "counts a marker only from the fleet's accounts (from_fleet)"),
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
    "fleet-pr": (
        2, "fetch_live_pr screens the conversation and the inline comments together "
           "(screen_thread)"),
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
        5, "screens each thread before caching it (_screen_cached_thread); the open-PR "
           "list keeps insider_rows of its reviews; the issue lists pass through "
           "_drop_outside_issues"),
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
    "fleet_pr_stamp.py": (
        1, "_pr_fields takes its field list as an argument; its callers ask for a pull "
           "request's labels, draft state and head only"),
    "fleet_trust.py": (2, "screen_thread's own reads of the REST rows that settle a thread"),
    "fleet_validate_stack.py": (
        1, "discover_children leaves out an outside account's issue (unvouched_rows)"),
}


def code_only(text):
    """`text` with each whole-line `#` comment blanked, line numbers kept."""
    return "\n".join("" if line.lstrip().startswith("#") else line
                     for line in text.split("\n"))


def python_value(text, start):
    """The expression at `start`, up to the comma or bracket that ends it."""
    depth, at = 0, start
    while at < len(text):
        string = PY_STRING.match(text, at)
        if string:
            at = string.end()
            continue
        char = text[at]
        if depth == 0 and (char in ",)]};" or (char == "\n" and text[start:at].strip())):
            break
        depth += (char in "([{") - (char in ")]}")
        at += 1
    return text[start:at]


def words_of(value, text, seen):
    """The field names in a shell word or the inside of a string."""
    fields = set(re.findall(r"[A-Za-z]+", REFERENCE.sub(" ", value)))
    for ref in REFERENCE.finditer(value):
        fields |= named_fields(ref.group(1) or ref.group(2), text, seen)
    return fields


def expression_fields(value, text, seen=frozenset()):
    """The field names in a Python expression; a name in it is looked up."""
    fields = set()
    for string in PY_STRING.finditer(value):
        fields |= words_of(string.group(1), text, seen)
    for name in re.findall(r"[\w.]+", PY_STRING.sub(" ", value)):
        fields |= named_fields(name, text, seen)
    return fields


def named_fields(name, text, seen):
    """The field names every assignment to `name` in this file gives it.

    `UNKNOWN` when the file does not say: an argument, an import, a command's
    output, or anything else that is not a plain assignment.
    """
    if not name or name in seen or not re.fullmatch(r"[A-Za-z_]\w*", name) or re.search(
            rf"\bdef \w+\([^)]*\b{name}\b", text):
        return {UNKNOWN}
    seen = seen | {name}
    fields, assigned = set(), False
    for match in re.finditer(rf"(?m)(?:^|[\s;]){name}(?::[^=\n]+)?(\s*)\+?=(?!=)", text):
        assigned = True
        shell = None if match.group(1) else SHELL_WORD.match("=" + text[match.end():])
        if shell:
            fields |= words_of(shell.group(1), text, seen)
        else:
            fields |= expression_fields(python_value(text, match.end()), text, seen)
    return fields if assigned else {UNKNOWN}


def json_fields(text, flag):
    """The field names one `--json` asks for; empty when it takes no value."""
    if not flag.group(1):
        word = SHELL_WORD.match(text, flag.end())
        return words_of(word.group(1), text, frozenset()) if word else set()
    comma = re.compile(r"\s*,\s*").match(text, flag.end())
    if not comma:
        return set()
    value = python_value(text, comma.end())
    # `add_argument("--json", action=...)` declares a tool's own flag, and
    # `"--json", *argv` passes one that takes no value.
    if re.match(r"\w+\s*=|\*", value):
        return set()
    return expression_fields(value, text)


def fetches(text):
    """Line numbers of the fetches of outside-writable text in `text`."""
    text = code_only(text)
    found = []

    def line_of(offset):
        return text.count("\n", 0, offset) + 1

    for flag in JSON_FLAG.finditer(text):
        fields = json_fields(text, flag)
        calls = GH_CALL.findall(text[max(0, flag.start() - 300):flag.start()])
        pull = bool(calls) and calls[-1] == "pr"
        if fields & (THREAD_FIELDS | {UNKNOWN}) or (fields & ISSUE_TEXT_FIELDS and not pull):
            found.append(line_of(flag.start()))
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
        self.assertEqual(fetches('args=(--json title,body)\ngh issue list "${args[@]}"\n'), [1])

    def test_a_field_list_in_a_variable_is_looked_up(self):
        for source in (
            'FIELDS="title,body"\ngh issue view "$n" --json "$FIELDS"\n',
            'fields=title,body\ngh issue view "$n" --json $fields\n',
            'BASE=body\nF="number,$BASE"\ngh issue view "$n" --json "${F}"\n',
            'gh issue view "$n" \\\n--json "number,$EXTRA"\n',
            'FIELDS = "title,body"\n["issue", "view", n, "--json", FIELDS]\n',
            'FIELDS = ("number,"\n          "body")\n["issue", "view", "--json", FIELDS]\n',
            'EXTRA = "body"\n["issue", "view", "--json", "number," + EXTRA]\n',
            'F = "reviews"\nrun(f"gh pr view {n} --json {F}")\n',
        ):
            self.assertEqual(len(fetches(source)), 1, source)
        for source in (
            'FIELDS="state,labels"\ngh issue view "$n" --json "$FIELDS"\n',
            'FIELDS = "title,body"\n["pr", "view", n, "--json", FIELDS]\n',
        ):
            self.assertEqual(fetches(source), [], source)

    def test_a_field_list_the_source_does_not_settle_is_found(self):
        for source in (
            'def view(n, fields):\n    return gh(["pr", "view", n, "--json", fields])\n',
            'from other import FIELDS\ngh(["issue", "view", n, "--json", FIELDS])\n',
            'gh(["issue", "view", n, "--json", other.FIELDS])\n',
            'gh(["issue", "view", n, "--json", ",".join(wanted)])\n',
            'local fields="$1"\ngh issue view "$n" --json "$fields"\n',
            'gh issue view "$n" --json "$(field_list)"\n',
        ):
            self.assertEqual(len(fetches(source)), 1, source)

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
            'parser.add_argument("--json", action="store_true")\n',
            'run([sweep, "--json", *argv[1:]])\n',
            'fleet-queue-list --json | jq .title\n',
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
