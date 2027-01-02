#!/usr/bin/env python3
"""Every read of text an outside account can write is on a list.

Anyone can open an issue, comment on a thread and submit a review, so a fleet
tool that fetches an issue's title or body, a comment or a review settles who
wrote it first (`fleet_trust.py`; the fleet tooling contracts, under "Text
from outside accounts"). This suite finds those fetches in the source
of every tool under `scripts/fleet/` and compares them with `READS`: the
number of fetches per file and how each is screened.

A new fetch changes a count and fails here. Settle its author, then update the
entry. What the source does not show counts as a fetch:

- an `issue` or `pr` `view`, `list` or `status` with no `--json` in the same
  statement, whether the flag is built elsewhere or left out (`gh` then prints
  the title and body);
- a `--json` whose field list is not a plain one, looked up in the same file
  when it is a variable. A tool's own valueless flag is included when nothing
  beside it says so: list that one with the reason;
- every GraphQL call, whatever its query asks for.

The detector reads source text for calls written the way tools write them. It
does not find a read whose command words are themselves assembled from pieces,
and it proves that a read was looked at, not that its guard is right: each
guard has its own suite.
"""
import ast
import re
import subprocess
import unittest
from pathlib import Path

FLEET = Path(__file__).resolve().parent.parent
ROOT = FLEET.parent.parent

# `--json`, with the quote that closes it when it is an argv element.
JSON_FLAG = re.compile(r"""--json\b(?!-)(["']?)""")
# The value after it in a shell command: one word of quoted and bare pieces.
SHELL_WORD = re.compile(r"""[\s=\\]+((?:"[^"\n]*"|'[^'\n]*'|[^\s"'])+)""")
# What follows a word in the source and is no part of it.
WORD_END = ")];|&`\\,.:"
# A tool's own `--json`, which takes no value: declared, compared or looked up
# in parsed flags, a case label, or in a usage line.
OWN_ARGUMENT = re.compile(r"""(?:add_argument\(|\.(?:get|one)\(|==)\s*["']?$""")
CASE_LABEL = re.compile(r"""(?:;;|\bin)\s*$""")
# `$(tool --json)`: the flag ends a command.
SUBSTITUTION = re.compile(r"""\$\([^()]*$""")
# After `--json` these redirect the command, start another flag or are a word no
# field is named. `gh` refuses such a `--json`, so the flag is the tool's own.
NO_VALUE = re.compile(
    r"""[ \t]*(?:[|>]|\d>)|[ \t]+["']?-|\s*,\s*["']-|[ \t]+[A-Za-z]+-[A-Za-z]""")
PY_STRING = re.compile(r"""[rbfRBF]{0,2}("[^"]*"|'[^']*')""")
# A value a field list takes from elsewhere: `$NAME`, `${NAME}`, `{name}`,
# `$(command)`, `%s`.
REFERENCE = re.compile(r"""\$\{?(\w+)[^}\s"',]*\}?|\{(\w*)[^}]*\}|\$\(|%s""")
# The object of the `gh` call a `--json` belongs to: `issue view`, `pr list`.
GH_CALL = re.compile(r"""\b(\w+)[\]})"',\s]+(?:view|list|checks|status)\b""")
# A `gh` call that prints or returns an issue's or a pull request's text, in a
# command line or as argv elements.
TEXT_CALL = re.compile(
    r"""(?<![\w-])(?:issue|pr)\b([\]})"',\s]+)(?:view|list|status)\b(?!-)""")
# A message that names the call: it opens the string a print or a log takes.
MESSAGE = re.compile(
    r"""(?:\b(?:log|warn|print|write|raise\s+\w+)\(\s*f?["'][^"'\n]*|\becho\s+["'][^"'$`\n]*)$""")
# `"issue view"|`: a case label, not a call.
CALL_LABEL = re.compile(r"""["']\s*[|)]""")
# What ends a command that goes on over continued lines.
COMMAND_END = re.compile(r"""(?<!\\)\n|[;|&]""")
GRAPHQL = re.compile(r"""\bapi["',\s]+graphql\b|["']graphql["']\s*,\s*["']-""")
# The REST thread reads: an issue's comments or timeline, a pull request's
# reviews or inline comments.
REST_THREAD = re.compile(
    r"""issues/[^\s"'<]*?(?:comments|timeline)\b|pulls/[^\s"'<]*?(?:reviews|comments)\b""")
# The REST reads of an issue itself: one by number, or the list.
REST_ISSUE = re.compile(
    r"""(?<=["'/ ])issues(?:["']\})?/(?:\$\{?\w+\}?|\{[^}]*\}|\d+|%[sd])(?=["'?])"""
    r"""|(?<=["'/])issues\?|(?<=/)issues(?=["'])|_rest_list\([^()]*["']issues["']""")
# Text being posted or changed, not read.
REST_WRITE = re.compile(r"""body=|["']body["']\s*:|\b(?:POST|PATCH|DELETE)\b""")

THREAD_FIELDS = {"comments", "reviews", "latestReviews"}
ISSUE_TEXT_FIELDS = {"title", "body"}
# A field list this suite cannot read from the source. It counts as a fetch.
UNKNOWN = "?"
SKIPPED_SUFFIXES = (".md", ".json", ".sample", ".txt")

# file -> (fetches the detector finds, how the author of each is settled)
READS = {
    "fleet_decline.py": (
        2, "records checks from_fleet before parsing and deleting duplicates, "
           "the issue read uses labels only"),
    "fleet-automerge": (
        5, "approval provenance counts only a lane account's review; comment_present "
           "counts a marker only from the fleet's accounts (from_fleet); the red-master "
           "list keeps numbers only; one GraphQL query reads master's workflow files, "
           "the other label names, master's tip and workflow runs"),
    "fleet-campaign-status": (1, "issues_naming passes over an outside account's issue"),
    "fleet-claim": (
        5, "fetch_issue_info and reservation-role refuse a body no trusted account "
           "wrote, which _issue_author_vouched reads; the plan census selects on "
           "authorAssociation; the drift-tracker list keeps numbers only"),
    "fleet-decisions": (
        2, "withhold_listing keeps the row and withholds an outside title and body; "
           "the other is a path prefix whose comments go to routed_heads (from_fleet)"),
    "fleet-dispatcher": (
        4, "fleet_completion.py ignores issue text, counts declines only from_fleet "
           "and ignores bystander events. For objections, fleet_decline.issue_digest "
           "hashes the issue text and only rest_trusted comments from the full thread. "
           "An unknown comment author prevents a digest"),
    "fleet-epic-status": (2, "screen_issue on the umbrella; insider_rows on its comments"),
    "fleet-issue": (
        5, "view screens the thread (screen_thread); set-field refuses an issue no "
           "trusted account opened, which one of the reads settles; ref_resolves keeps "
           "a number only; ledger reads only is_steward_ledger rows"),
    "fleet-jobs": (2, "no fetch: its own --json, named to its flag parser"),
    "fleet-master-red": (
        4, "lane_merge reads labels only. try_revert rechecks an incident that "
           "open_incidents screened with opened_by_fleet. restore_issues reads state "
           "and labels only. settle_proposal reads state only"),
    "fleet-migrate-plan-files": (1, "is_steward_ledger and from_fleet"),
    "fleet-nit-close-for-pr": (1, "acts only on an issue the owner or a bot opened"),
    "fleet-perf-capture": (
        2, "existing_comments keeps only from_fleet rows; opened_by_trusted settles each "
           "item of the GraphQL candidate list before its request is read"),
    "fleet-plan-lint": (
        1, "insider_rows on the comments; the title counts only from the owner or a bot"),
    "fleet-pr": (
        2, "fetch_live_pr screens the conversation and the inline comments together "
           "(screen_thread)"),
    "fleet-pr-body-lint": (
        2, "the snapshot keeps insider_rows only, beside a title and body withheld "
           "unless rest_trusted"),
    "fleet-pr-closes-lint": (
        1, "the GraphQL query asks for issue numbers, states and repository names only"),
    "fleet-pr-overlap": (
        2, "screen_issue before the Blocked-by line is read; the GraphQL query asks for "
           "a count only"),
    "fleet-queue-backfill-model-labels": (
        1, "labels only an issue the owner or a bot opened"),
    "fleet-queue-ingest": (
        3, "insider_rows on the plan comments; both views take their numbers from "
           "the scout's projection, which holds no outside account's issue"),
    "fleet-queue-list": (
        2, "drops an outside account's issue (unvouched_rows), settled from the REST list"),
    "fleet-ratchet-grade": (1, "no fetch: the baseline checker's own --json"),
    "fleet-render-watch": (1, "the tracker lookup requires author_trusted"),
    "fleet-retro": (
        1, "one GraphQL launcher for three queries, none of which asks for a title, "
           "a body, a comment or a review: numbers, times, sizes, changed paths that "
           "are only compared with a prefix, and label names"),
    "fleet-review-verdict": (
        2, "one path in two spellings; the reviews go to fleet_review_replay.py, "
           "which passes over a review no insider wrote"),
    "fleet-start-next-task": (
        1, "the --jq program selects on the author before it takes the title"),
    "fleet-state-scout": (
        13, "_pending_proposal reads only the newest is_steward_ledger match; "
            "screens each thread before caching it (_screen_cached_thread); the open-PR "
            "list keeps insider_rows of its reviews; the issue lists pass through "
            "_drop_outside_issues; a blocker's own row gives its state only; the GraphQL "
            "query asks for the rate limit only"),
    "fleet-survey": (
        1, "withhold_listing keeps the row and withholds an outside title and body"),
    "fleet-triage-sweep": (
        5, "list and apply settle every issue author through fleet_trust; stamp settles "
           "the named issue author, and a Triage comment counts only from the fleet's "
           "accounts"),
    "fleet-validate-stack": (2, "screen_issue on a named child and on the umbrella"),
    "fleet_checks_red.py": (1, "routed_heads and inherited_reported keep from_fleet rows"),
    "fleet_close_delivered.py": (
        1, "the title goes into the ledger of an issue the scout's screened task "
           "list named; no role reads it back"),
    "fleet_decision_round.py": (
        1, "withhold_listing keeps each row and withholds an outside title and body"),
    "fleet_codex.py": (1, "no fetch: the Codex CLI's own --json"),
    "fleet_codex_policy.py": (
        5, "no fetch: commands its policy rules name and its policy check is asked about"),
    "fleet_gh_fallback.py": (
        5, "comment recovery requires from_fleet. The comment census projects "
           "the association that census selects on; an issue's text goes to a caller "
           "listed here; one is an error message and one a comment"),
    "fleet_guard_bash.py": (
        2, "no fetch: the endpoint patterns its thread-read rule refuses"),
    "fleet_master_ci.py": (
        3, "a tracker counts only when opened_by_fleet; its comments keep from_fleet rows"),
    "fleet_merge_hold.py": (
        2, "records, receipts and evidence each check from_fleet; the issue row "
           "gives its state and labels, never its text"),
    "fleet_merge_hold_retire.py": (
        3, "the rows of the items with a label give their number, state and labels, and "
           "those of the discussions number and labels; the third deletes a label"),
    "fleet_pr_stamp.py": (
        1, "_pr_fields takes its field list as an argument; its callers ask for a pull "
           "request's labels, draft state and head only"),
    "fleet_restack_carry.py": (
        1, "the GraphQL queries ask for branch names and commit ids only"),
    "fleet_review_transaction.py": (
        3, "one review list, read under the panes' login: own_pending and the submit "
           "scan keep that login's rows, pending_journal a FLEET_REVIEW_ACTORS login's, "
           "and head_review passes over a review no insider wrote; the write answers "
           "with the review it made; the GraphQL query lists PENDING reviews, which "
           "GitHub shows only to their author"),
    "fleet_trust.py": (
        5, "its own reads of the REST rows that settle an issue (unvouched_rows, "
           "item_trusted) or a thread (screen_thread)"),
    "fleet_validate_stack.py": (
        1, "discover_children leaves out an outside account's issue (unvouched_rows)"),
    "lint_rules_sweeps.py": (1, "no fetch: fleet-rules-sweep's own --json"),
}


def code_only(text):
    """`text` with whole-line `#` comments and, in Python, docstrings blanked.

    Line numbers are kept."""
    lines = text.split("\n")
    try:
        nodes = list(ast.walk(ast.parse(text)))
    except (SyntaxError, ValueError):
        nodes = []
    for node in nodes:
        if isinstance(node, ast.Expr) and isinstance(node.value, ast.Constant) \
                and isinstance(node.value.value, str):
            for at in range(node.lineno - 1, node.end_lineno):
                lines[at] = ""
    return "\n".join("" if line.lstrip().startswith("#") else line for line in lines)


def python_value(text, start, whole_list=False):
    """The expression at `start`, up to the comma or bracket that ends it.

    With `whole_list`, the rest of the list `start` is in."""
    depth, at = 0, start
    while at < len(text):
        string = PY_STRING.match(text, at)
        if string:
            at = string.end()
            continue
        char = text[at]
        if depth == 0 and (char in ")]}" or (not whole_list and (
                char in ",;" or (char == "\n" and text[start:at].strip())))):
            break
        depth += (char in "([{") - (char in ")]}")
        at += 1
    return text[start:at]


def words_of(value, text, seen):
    """The field names in a shell word or the inside of a string.

    `UNKNOWN` is among them when any of it is not a plain comma-joined list."""
    fields = set()
    for ref in REFERENCE.finditer(value):
        fields |= named_fields(ref.group(1) or ref.group(2), text, seen)
    literal = REFERENCE.sub("$", value).replace('"', "").replace("'", "")
    if not re.fullmatch(r"(?:[A-Za-z]+|\$|)(?:,(?:[A-Za-z]+|\$|))*", literal):
        fields.add(UNKNOWN)
    return fields | set(re.findall(r"[A-Za-z]+", literal))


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
            rf"\bdef \w+\([^)]*\b{name}\b|\b(?:for|read|mapfile|printf -v)\b[^\n;|]*\b{name}\b",
            text):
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
    """The field names one `--json` asks for; empty when it takes no value.

    `UNKNOWN` when it takes one and the source beside it does not show which,
    as when the flag and its value go into an argument array separately."""
    before, quoted = text[:flag.start()], flag.group(1)
    if OWN_ARGUMENT.search(before[-80:]) or NO_VALUE.match(text, flag.end()):
        return set()
    comma = quoted and re.compile(r"\s*,\s*").match(text, flag.end())
    if comma:
        return expression_fields(python_value(text, comma.end()), text) or {UNKNOWN}
    after = text[flag.end():flag.end() + 1]
    if not quoted and (
            after == "`" or (after == "]" and before.endswith("["))
            or (after == ")" and (CASE_LABEL.search(before) or SUBSTITUTION.search(before)))):
        return set()
    # The value may come later, from whatever the flag was put into.
    if before.endswith("=") or re.compile(r"[ \t]*(?:\n|$)").match(text, flag.end()):
        return {UNKNOWN}
    word = SHELL_WORD.match(text, flag.end())
    return (words_of(word.group(1).rstrip(WORD_END), text, frozenset()) if word else set()
            ) or {UNKNOWN}


def shows_json(text, call):
    """Whether the statement a `TEXT_CALL` is in has a `--json` after it.

    One that has is judged by its field list."""
    if "," in call.group(1):
        # The match ends inside the quotes of an argv element.
        rest = python_value(text, call.end() + 1, whole_list=True)
    else:
        end = COMMAND_END.search(text, call.end())
        rest = text[call.end():end.start() if end else len(text)]
    return bool(JSON_FLAG.search(rest))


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
    for call in TEXT_CALL.finditer(text):
        if not (MESSAGE.search(text[max(0, call.start() - 200):call.start()])
                or CALL_LABEL.match(text, call.end()) or shows_json(text, call)):
            found.append(line_of(call.start()))
    found.extend(line_of(call.start()) for call in GRAPHQL.finditer(text))
    for pattern in (REST_THREAD, REST_ISSUE):
        for match in pattern.finditer(text):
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
        self.assertEqual(fetches('args=(--json title,body)\ngh issue list "${args[@]}"\n'), [1, 2])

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
            'read -r F\nF=state\ngh issue view "$n" --json "$F"\n',
            'run(f"gh issue view {n} --json " + FIELDS)\n',
            'run("gh issue view 7 --json {}".format(fields))\n',
            'gh(["issue", "view", n, "--json", *rest])\n',
        ):
            self.assertEqual(len(fetches(source)), 1, source)

    def test_a_flag_apart_from_its_field_list_is_found(self):
        fields = 'FIELDS="title,body"\n'
        call = 'gh "${args[@]}"\n'
        for source in (
            'args=(issue view "$n" --json)\nargs+=("$FIELDS")\n' + call,
            'args=(issue view "$n" "--json")\nargs+=("$FIELDS")\n' + call,
            'args=(issue view "$n" "--json" "$FIELDS")\n' + call,
            'args=(issue view "$n" "--json=$FIELDS")\n' + call,
            'flag=--json\ngh issue view "$n" "$flag" "$FIELDS"\n',
            'flag="--json"\ngh issue view "$n" "$flag" "$FIELDS"\n',
            'gh issue view "$n" --json state,"$FIELDS"\n',
            'args="issue view $n --json"\ngh $args "$FIELDS"\n',
            'set -- issue view "$n" --json\ngh "$@" "$FIELDS"\n',
            'set -- issue view "$n" --json; gh "$@" "$FIELDS"\n',
        ):
            self.assertTrue(fetches(fields + source), source)
        for source in (
            'args = ["issue", "view", n, "--json"]\nargs.append(FIELDS)\n',
            'args.append("--json")\nargs.append(FIELDS)\n',
            'args += ["--json"] + [FIELDS]\n',
            'args += ("--json",)\nargs += (FIELDS,)\n',
        ):
            self.assertEqual(len(fetches('FIELDS = "title,body"\n' + source)), 1, source)

    def test_a_call_with_no_json_flag_in_sight_is_found(self):
        for source in (
            'flag="--""json"\ngh issue view 1 "$flag" title,body\n',
            'flag=--js; flag+=on\ngh issue view 1 "$flag" title,body\n',
            'gh issue view 1 --"json" title,body\n',
            'gh issue view 1 "$flag" title,body\nfleet-survey --json | jq .\n',
            'gh pr view 7 \\\n  "$flag" comments\n',
            'args=(issue view "$n")\nargs+=("$flag" "$FIELDS")\ngh "${args[@]}"\n',
            'gh issue view "$n" --comments\n',
            'body=$(gh issue view "$n")\n',
            'echo "$(gh issue view "$n")"\n',
            'gh issue status\n',
            'FLAG = "--" + "json"\ngh(["issue", "view", n, FLAG, "title,body"])\n',
            'gh(["issue", "list",\n    "--repo", slug])\n',
            'subprocess.Popen(f"gh issue view {n}", shell=True)\n',
        ):
            self.assertTrue(fetches(source), source)
        # A call and a flag on a later line of shell are counted apart.
        for source, lines in (
            ('args=(issue view "$n")\nargs+=(--json)\nargs+=("$F")\ngh "${args[@]}"\n', [1, 2]),
            ('args=(\n  issue view "$n"\n  --json\n)\nargs+=("$F")\ngh "${args[@]}"\n', [2, 3]),
        ):
            self.assertEqual(fetches(source), lines, source)

    def test_a_graphql_call_is_found(self):
        for source in (
            'gh api graphql -f query="$QUERY"\n',
            'gh([\n    "api",\n    "graphql",\n    "-f", f"query={QUERY}"])\n',
            'args = ["graphql", "-f", f"query={query}"]\n',
        ):
            self.assertEqual(len(fetches(source)), 1, source)

    def test_a_rest_issue_read_is_found(self):
        for source in (
            'gh api "repos/$slug/issues/$n"\n',
            'gh api "repos/$slug/issues?state=open&per_page=100"\n',
            'gh api "repos/$slug/issues"\n',
            'rest(f"issues/{number}")\n',
            '_rest_list(repo, "issues", {"state": "open"})\n',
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
            'fleet-queue-list --json | jq .title\n',
            'fleet-survey --json --repo game\n',
            'rows=$(fleet-survey --json)\n',
            'case "$1" in\n    --json) JSON=1; shift ;;\nesac\n',
            'case "$1" in\n    -q) Q=1 ;;\n    --json)\n        JSON=1 ;;\nesac\n',
            'echo "Usage: fleet-queue-list [--json]"\n',
            'if "--json" in argv or argv[0] == "--json":\n    pass\n',
            'def f():\n    """Rows of a `gh issue view --json` call."""\n',
            'gh api "repos/$slug/issues/$n/labels"\n',
            'gh api -X PATCH "repos/$slug/issues/$n" -f state=closed\n',
            'url = f"https://github.com/{slug}/issues/new"\n',
            'gh(["issue", "view", n, "--repo", slug,\n    "--json", "state"])\n',
            'gh issue view "$n" --repo "$r" \\\n    --json state\n',
            'log(f"gh issue view {n}: bad JSON: {e}")\n',
            'raise Unreadable("gh pr list: not JSON")\n',
            'echo "gh issue list failed" >&2\n',
            'case "$1 $2" in\n    "issue view"|"issue list") return 0 ;;\nesac\n',
            'echo "  fleet-issue view <N>"\n',
            'POOLS = ("core", "graphql")\n',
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
