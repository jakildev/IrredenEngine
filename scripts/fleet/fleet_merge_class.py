"""Pure decision core for the tier-0 auto-merge lane.

These functions carry the whole merge-authority contract, each a pure function
of its inputs so the hermetic suite pins every arm:

- `classify_paths` maps a PR's complete changed-file set to the narrowest path
  class that holds it (`auto:rebless`, `auto:docs`, `auto:mixed`, `auto:all`;
  `human` for an empty set or one `owner_path_reason` holds); `grant` says
  whether that class is enabled by the human-owned configuration.
- `owner_path_reason` holds a set that touches an objective file for the owner,
  under every class list. The lane and the digest both call it.
- `author_block_reason` admits only a PR opened by a lane account from a
  branch of the repository itself. The repository is public: a pull request
  from anyone else, or from a fork, is never the lane's to merge.
- `label_block_reason` is the one canonical label predicate: `fleet:approved`
  is required, and every label the merger ladder parks on (plus the lane's own
  additions) refuses. Smoke debt refuses only where the configuration says
  the lane waits for it. `covers` lets a drift test prove the predicate stays
  a superset of the scout's and `fleet-rebase`'s park sets.
- `master_red_block_reason` holds the lane while a red-master tracker is open,
  for every PR except one that closes it (`closing_numbers` reads which), and
  `master_red_gate` applies the owner's red-master policy to it: which open
  incidents a PR may merge through when its trial adds no failure to master's.
- `read_enablement` parses `~/.fleet/fleet-up.conf` for the enabled classes,
  the repos the lane may merge in, the lane accounts, the smoke-debt policy,
  the hold window, the trial switch and the red-master policy. It
  is the only enablement input: no CLI flag and no environment variable can
  turn a class or a repo on, and anything malformed means an empty enabled set.
- `summarize_paths` is what a merge touched, for the ledger and the digest.
- `is_merge_refusal` separates a GitHub answer from a request that never
  received one, so the lane and digest apply the same retry policy.
- `workflow_holds` reads from the ledger which heads GitHub refused because the
  fleet's App lacks the `workflows` permission, so the lane and digest agree on
  which holds those are and which of them the owner merges.

`profile_class` is the historical eight-row profile from the lane's design
issue; it exists for the checked-in fixture and never grants a merge.
"""

import json
import os
import re
from dataclasses import dataclass, field
from pathlib import Path

ALL_CLASS = "all"
KNOWN_CLASSES = ("rebless", "docs", "ratchet", ALL_CLASS)
KNOWN_REPOS = ("engine", "game")
DEFAULT_REPOS = frozenset({"engine"})
REVERT_BRANCH = re.compile(r"fleet/revert-\d+-(\d+)-[0-9a-f]{12}")
REVERT_TITLE_PREFIX = 'Revert "'
REQUIRED_LABEL = "fleet:approved"
# The owner's permit for a baseline raise (fleet_baseline_status.OWNER_LABEL).
# It is the one `human:` label that refuses nothing: the `baseline-edits` gate
# reads it, and fleet_label_guard.py keeps a dispatched session from writing it.
BASELINE_RAISE_LABEL = "human:baseline-raise"
REREVIEW_WORKFLOW_PREFIX = "Auto re-review"
MASTER_RED_LABEL = "fleet:master-red"
# The merge-only hold (fleet_merge_hold.py): this name when a person applies it,
# and `<this>-<record id>` for each hold the tool sets. Only the lane refuses
# them; no other skip set does, so review, amend and rebase work go on. A hold
# whose reading is posted carries `<this>-<record id>.<head>` instead, one for
# each head that has a reading, and refuses every head none of them names. For
# such a head the names prove nothing: fleet_merge_hold.block_reason reads the
# record behind them.
MERGE_HOLD_LABEL = "fleet:merge-hold"
MERGE_HOLD_HEAD_CHARS = 12
_HOLD_NAME_RE = re.compile(
    rf"{MERGE_HOLD_LABEL}-(\d+)(?:\.([0-9a-f]{{{MERGE_HOLD_HEAD_CHARS}}}))?")
SMOKE_DEBT_POLICIES = ("merge", "wait")
MASTER_RED_POLICIES = ("through", "hold")
# The one workflow whose failures are itemized by suite and can be read again
# on this host, by file name as an incident's marker spells it.
SUITE_WORKFLOW = "fleet-tests.yml"

_REFERENCES_RE = re.compile(r"(?:^|/)test/references/")
_SCREENSHOTS_PREFIX = "docs/pr-screenshots/"
OBJECTIVES_PREFIX = "docs/design/objectives/"
_DOCS_EXCLUDED_PREFIXES = (".claude/", OBJECTIVES_PREFIX, "docs/agents/")
_DOCS_EXCLUDED_BASENAME = "CLAUDE.md"
_SMOKE_DEBT_RE = re.compile(r"fleet:needs-[a-z0-9]+-smoke")
# A bare account, a `name[bot]` actor, or gh's `app/<slug>` spelling of an App.
_LOGIN_RE = re.compile(r"(?:app/)?[A-Za-z0-9][A-Za-z0-9-]*(?:\[bot\])?")

# The trees a digest reader scans an auto-merge for: the fleet's own tooling,
# checks and instructions, and any agent-instruction file.
_CONTROL_PREFIXES = (".claude/", ".github/", "scripts/fleet/", "docs/agents/",
                     OBJECTIVES_PREFIX)
_INSTRUCTION_BASENAMES = ("CLAUDE.md", "AGENTS.md")
_TWO_SEGMENT_AREAS = ("engine", "creations", "docs", "scripts")
MAX_AREAS = 4

def _ratchet_paths():
    """Load the canonical registry only when path classification needs it.

    Most Fleet readers install this module's pure label/config helpers without
    the engine source tree. Ratchet classification runs from that tree, where
    the canonical registry is available one directory above this module.
    """
    import sys

    sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
    import ratchet_registry

    return ratchet_registry.BY_PATH


_TRANSIENT_MERGE_FAILURES = (
    "api rate limit",
    "rate limit exceeded",
    "secondary rate limit",
    "error connecting to",
    "try the merge again",
)
_TRANSPORT_REQUEST_RE = re.compile(r'\b(?:get|post|put|patch|delete) "https?://')

WORKFLOW_PREFIX = ".github/workflows/"
WORKFLOW_REFUSAL = "refusing to allow a github app to create or update workflow"
# The gh client's own pre-check on the merge state. A missing required check
# gives the same text, so alone it says nothing about workflow files.
POLICY_REFUSAL = "the base branch policy prohibits the merge"
WORKFLOW_HOLD_REASON = "edits a workflow file; the fleet's app may not merge it"
# Ledger events: the outcome of one head's hold, and the release of every hold
# in a repository.
WORKFLOW_OUTCOME_EVENT = "workflow-hold"
WORKFLOW_RELEASE_EVENT = "workflow-hold-released"
# GitHub's refusal of a call for want of any App permission.
PERMISSION_REFUSAL = "Resource not accessible by"
# The ledger's record of the lane's call to re-run a cancelled run.
RERUN_EVENT = "rerun"
OWNER_OUTCOME = "owner"

# Exact labels that refuse a grant. The first group mirrors
# fleet_launch_admission::MERGER_PROJECTION_SKIP_LABELS, the second
# fleet-rebase::SKIP_LABEL_RE, the third the lane's own holds; the drift test
# in tests/test_fleet_merge_class.py reads both sources and fails when either
# gains a label this set lacks.
BLOCKING_EXACT = frozenset({
    "fleet:wip", "human:wip", "fleet:fork-of-other-pr", "fleet:design-blocked",
    "fleet:design-proposed", "fleet:needs-info", "fleet:gated",
    "human:needs-fix", "human:blocker", "fleet:needs-fix", "human:re-review",
    "fleet:needs-human", "fleet:needs-perf-capture",
    "fleet:semantic-conflict",
    "fleet:has-nits", "fleet:needs-opus-recheck", "fleet:changes-made",
    "fleet:awaiting-upstream-review", "fleet:human-amending", "fleet:stalled",
    "fleet:merger-cooldown", "fleet:sweep-cooldown", "fleet:auto-merged",
    MERGE_HOLD_LABEL,
})
# Prefixes that refuse a grant: every human-owned label but
# BASELINE_RAISE_LABEL (human:hold included), every design state, every live
# claim lane, and every merge hold.
BLOCKING_PREFIXES = (
    "human:",
    "fleet:design-",
    "fleet:claim-",
    "fleet:amending-",
    "fleet:resolving-",
    "fleet:reviewing-",
    f"{MERGE_HOLD_LABEL}-",
)


def rereview_state(workflow_name, status, conclusion):
    """What a run says about an approval surviving the push it ran for.

    None for a run of any other workflow. "pending" until the run completes,
    then "kept" (success), "skipped", or "unsettled" for every other
    conclusion. Status and conclusion match in either case: the check rollup
    spells them upper, the runs API lower.

    A run is skipped when `fleet:approved` was absent at the push, so it reads
    as a head with no run: it neither holds an approval (`rereview_holds`) nor
    vouches for one stamped later (`rereview_vouches`)."""
    if not str(workflow_name or "").startswith(REREVIEW_WORKFLOW_PREFIX):
        return None
    if str(status or "").lower() != "completed":
        return "pending"
    return {"success": "kept", "skipped": "skipped"}.get(str(conclusion or "").lower(), "unsettled")


def rereview_holds(state):
    """The approval may be stripped by a run that has not finished, or is
    still owed by one that ended without looking."""
    return state in ("pending", "unsettled")


def rereview_vouches(state):
    """The run looked at the pushed head and kept the approval."""
    return state == "kept"


def is_merge_refusal(error):
    """True when GitHub answered the merge request and refused it.

    Transport, server and rate-limit failures say nothing about whether the
    requested merge was acceptable. Every other response is a refusal so an
    unfamiliar GitHub error eventually becomes visible instead of looping.
    """
    text = str(error or "").lower()
    if (_TRANSPORT_REQUEST_RE.search(text)
            or any(fragment in text for fragment in _TRANSIENT_MERGE_FAILURES)):
        return False
    return re.search(r"\bhttp\s+5\d\d\b", text) is None


def is_workflow_refusal(error, seen=False):
    """True when GitHub refused the merge for want of the `workflows`
    permission. With `seen`, an earlier refusal of the same head said so, and
    the client's merge-state refusal is the same one."""
    text = " ".join(str(error or "").lower().split())
    return WORKFLOW_REFUSAL in text or (seen and POLICY_REFUSAL in text)


@dataclass
class WorkflowHold:
    held: bool = False
    since: str = ""     # the first of the refusals since the latest release
    refusals: int = 0   # refusals since the latest release
    owner: bool = False  # no branch update cures it: the owner merges


def workflow_holds(events, slug):
    """{(pr, head): WorkflowHold} for each head of `slug` that GitHub ever
    refused for want of the `workflows` permission, read from the lane's ledger
    in order. A release ends every hold recorded before it; a PR the lane
    merged has none."""
    holds = {}
    for entry in events:
        if entry.get("repo") != slug:
            continue
        event, pr = entry.get("event"), entry.get("pr")
        key = (pr, entry.get("head"))
        if event == "merge-failed":
            if not is_workflow_refusal(entry.get("error"), seen=key in holds):
                continue
            hold = holds.setdefault(key, WorkflowHold())
            if not hold.held:
                hold.held, hold.since = True, str(entry.get("ts") or "")
            hold.refusals += 1
        elif event == WORKFLOW_OUTCOME_EVENT:
            if key in holds and holds[key].held:
                holds[key].owner = entry.get("outcome") == OWNER_OUTCOME
        elif event == WORKFLOW_RELEASE_EVENT:
            holds = {k: WorkflowHold() for k in holds}
        elif event == "merge":
            holds = {k: hold for k, hold in holds.items() if k[0] != pr}
    return holds


def is_rebless_path(path):
    """A PR screenshot, or a file in any `test/references/` tree that is not
    nested inside another test tree (a test fixture's own references). The
    rule names no repo's layout, so it holds for every repo the lane serves."""
    if path.startswith(_SCREENSHOTS_PREFIX):
        return True
    m = _REFERENCES_RE.search(path)
    if not m:
        return False
    return not any(seg in ("test", "tests") for seg in path[: m.start()].split("/"))


def is_docs_path(path):
    if not path.endswith(".md"):
        return False
    if path.startswith(_DOCS_EXCLUDED_PREFIXES):
        return False
    return os.path.basename(path) != _DOCS_EXCLUDED_BASENAME


@dataclass(frozen=True)
class Verdict:
    kind: str  # auto:rebless | auto:docs | auto:ratchet | auto:mixed | auto:all | human
    reason: str
    classes: frozenset = field(default_factory=frozenset)  # the classes the set draws on

    @property
    def is_auto(self):
        return self.kind != "human"


def owner_path_reason(touched):
    """Why only the owner merges a change to these paths, or None. `touched`
    holds both sides of a rename: moving an objective out of its directory
    changes it as much as an edit does."""
    path = next((p for p in touched if p.startswith(OBJECTIVES_PREFIX)), None)
    return path and f"{path} is an objective file, which only the owner merges"


def classify_paths(paths, renamed_from=()):
    """The narrowest path class that holds a complete changed-file set. `all`
    holds any path, so one path outside rebless, docs, and ratchet makes the set
    `auto:all`; an empty set belongs to no class, and neither does one that
    `owner_path_reason` holds. `renamed_from`, the old paths of its renames,
    feeds that rule alone."""
    paths = list(paths)
    if not paths:
        return Verdict("human", "no changed files")
    reason = owner_path_reason([*paths, *renamed_from])
    if reason:
        return Verdict("human", reason)
    used = set()
    for path in paths:
        if path in _ratchet_paths():
            used.add("ratchet")
        elif is_rebless_path(path):
            used.add("rebless")
        elif is_docs_path(path):
            used.add("docs")
        else:
            return Verdict("auto:all", f"{path} is outside the rebless and docs classes",
                           frozenset({ALL_CLASS}))
    if used == {"rebless"}:
        return Verdict(
            "auto:rebless", f"{len(paths)} reference/screenshot file(s)", frozenset(used)
        )
    if used == {"docs"}:
        return Verdict(
            "auto:docs",
            f"{len(paths)} markdown file(s) outside the instruction tiers",
            frozenset(used),
        )
    if used == {"ratchet"}:
        return Verdict(
            "auto:ratchet", f"{len(paths)} registered ratchet baseline file(s)", frozenset(used)
        )
    return Verdict(
        "auto:mixed", f"{len(paths)} file(s) across {', '.join(sorted(used))}", frozenset(used)
    )


def grant(verdict, enabled):
    """(eligible, reason): an auto verdict is a grant when `all` is enabled or
    every class it draws on is."""
    enabled = frozenset(enabled)
    if not verdict.is_auto:
        return False, verdict.reason
    if ALL_CLASS in enabled:
        return True, verdict.kind
    missing = sorted(verdict.classes - enabled)
    if missing:
        if not enabled:
            return False, f"{verdict.kind}: lane disabled (no class enabled)"
        if verdict.classes == {ALL_CLASS}:
            return False, f"{verdict.reason}; class all not enabled"
        return False, f"{verdict.kind}: class {','.join(missing)} not enabled"
    return True, verdict.kind


def path_area(path):
    parts = path.split("/")
    if len(parts) == 1:
        return "(root)"
    if parts[0] in _TWO_SEGMENT_AREAS and len(parts) > 2:
        return "/".join(parts[:2])
    return parts[0]


def summarize_paths(paths):
    """What a change touched: its file count, its areas by file count (largest
    first, at most MAX_AREAS) and the flags `fleet-control` and
    `instructions`."""
    paths = list(paths)
    counts = {}
    for path in paths:
        area = path_area(path)
        counts[area] = counts.get(area, 0) + 1
    areas = [area for area, _ in sorted(counts.items(), key=lambda kv: (-kv[1], kv[0]))]
    flags = []
    if any(path.startswith(_CONTROL_PREFIXES) for path in paths):
        flags.append("fleet-control")
    if any(os.path.basename(path) in _INSTRUCTION_BASENAMES for path in paths):
        flags.append("instructions")
    return {"files": len(paths), "areas": areas[:MAX_AREAS], "flags": flags}


def lane_authors(enablement, slug):
    """The accounts whose pull requests and reviews the lane accepts in `slug`:
    FLEET_AUTOMERGE_AUTHORS, else the repository's owner."""
    return enablement.authors or frozenset({slug.split("/", 1)[0].lower()})


def author_block_reason(login, cross_repository, authors):
    """None when a lane account opened the PR from a branch of the repository
    itself. Logins compare case-insensitively; an unreadable field refuses."""
    if not login:
        return "PR author unreadable"
    if str(login).lower() not in authors:
        return f"opened by {login}, not a lane account (FLEET_AUTOMERGE_AUTHORS)"
    if cross_repository is not False:
        return "head branch is in a fork"
    return None


def read_ledger(path, *, strict=False):
    events = []
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            for line in f:
                line = line.strip()
                if not line:
                    continue
                try:
                    entry = json.loads(line)
                except ValueError:
                    if strict:
                        raise
                    continue
                if isinstance(entry, dict) and entry.get("event"):
                    events.append(entry)
    except FileNotFoundError:
        pass
    except OSError:
        if strict:
            raise
    return events


def reverts(body, slug, pr):
    return bool(re.search(rf"Reverts {re.escape(slug)}#{pr}(?!\d)", body))


def closing_numbers(pr, slug):
    """The issues of `slug` a PR record's `closingIssuesReferences` closes on
    merge; a reference into another repository is not one of them."""
    numbers = set()
    for ref in pr.get("closingIssuesReferences") or []:
        if not isinstance(ref, dict) or not isinstance(ref.get("number"), int):
            continue
        repo = ref.get("repository") or {}
        owner = (repo.get("owner") or {}).get("login")
        if owner and repo.get("name") and f"{owner}/{repo['name']}".lower() != slug.lower():
            continue
        numbers.add(ref["number"])
    return numbers


def master_red_block_reason(open_trackers, closes):
    """None when no red-master tracker is open or the PR closes one of them."""
    trackers = sorted(set(open_trackers))
    if not trackers or set(closes) & set(trackers):
        return None
    return (f"master is red ({', '.join(f'#{n}' for n in trackers)}): "
            "only a PR that closes it merges")


def master_red_gate(open_trackers, closes, enablement):
    """`(through, reason)`: the open suite incidents a PR may merge through on
    its trial's word, in order, and why red master holds it, or None.
    `open_trackers` maps each incident to the workflow its marker names, or
    None. A PR that closes any open incident passes under either policy and
    merges through none, so its trial has to be green. The trial reads suites,
    so it can vouch for no other workflow: under `through` an incident for one
    holds every PR that closes no open incident."""
    closes = set(closes)
    others = {n for n, workflow in open_trackers.items() if workflow != SUITE_WORKFLOW}
    if enablement.master_red_through and others and not closes & set(open_trackers):
        return (), master_red_block_reason(others, closes)
    if (enablement.master_red_through and enablement.trial_enabled
            and open_trackers and not closes & set(open_trackers)):
        return tuple(sorted(open_trackers)), None
    return (), master_red_block_reason(open_trackers, closes)


def _check_run_start(item):
    """A check run's start time, "" when it has none to order by. GitHub
    writes year 1 for a run that never started."""
    if not isinstance(item, dict) or item.get("__typename") != "CheckRun":
        return ""
    started = item.get("startedAt")
    if not isinstance(started, str) or started.startswith("0001-"):
        return ""
    return started


def drop_superseded_cancelled(rollup, green):
    """`rollup` without each cancelled check run that a later run of the same
    workflow and name replaced with a conclusion in `green`.

    GitHub lists every run of a check on the head, so a run that a second
    event cancelled (a body edit landing on a push) stays in the rollup
    beside the run that replaced it, while the merge box shows only the
    later one. A cancelled run carries no verdict, so dropping it hides
    nothing. Nothing else is superseded: a failure stays whatever ran after
    it, and a cancelled run with no later green run of its own check stays.
    An entry that is not a check run, or has no start time to order by,
    passes through untouched."""
    entries = list(rollup or ())
    newest_green = {}
    for item in entries:
        started = _check_run_start(item)
        if started and item.get("status") == "COMPLETED" and item.get("conclusion") in green:
            key = (item.get("workflowName"), item.get("name"))
            newest_green[key] = max(newest_green.get(key, ""), started)

    def superseded(item):
        started = _check_run_start(item)
        return bool(started and item.get("status") == "COMPLETED"
                    and item.get("conclusion") == "CANCELLED"
                    and started < newest_green.get(
                        (item.get("workflowName"), item.get("name")), ""))

    return [item for item in entries if not superseded(item)]


def is_smoke_debt(label):
    return bool(_SMOKE_DEBT_RE.fullmatch(label))


_PROFILE_TEST_RE = re.compile(r"^(?:test/|creations/demos/[^/]+/test/|scripts/(?:[^/]+/)*tests/)")
_PROFILE_TOOLING_RE = re.compile(r"^(?:scripts/fleet/|\.github/workflows/)")


def profile_class(paths):
    """The design issue's eight-row historical profile of a changed-file set:
    rebless | docs | docs-agents | test | fleet-tooling | claude | objective |
    code. Precedence: the gated trees first (an instruction edit is never a
    docs merge), then the pure classes, then the tooling classes that admit
    docs and tests alongside."""
    paths = list(paths)
    if not paths:
        return "code"
    if any(p.startswith(OBJECTIVES_PREFIX) for p in paths):
        return "objective"
    if any(p.startswith(".claude/") for p in paths):
        return "claude"
    if all(is_rebless_path(p) for p in paths):
        return "rebless"
    if all(p.endswith(".md") for p in paths):
        return "docs-agents" if any(p.startswith("docs/agents/") for p in paths) else "docs"
    if all(_PROFILE_TEST_RE.match(p) or p.endswith(".md") for p in paths):
        return "test"
    if all(
        _PROFILE_TOOLING_RE.match(p) or _PROFILE_TEST_RE.match(p) or p.endswith(".md")
        for p in paths
    ):
        return "fleet-tooling"
    return "code"


def covers(label):
    """True when the predicate refuses `label`: an exact name, or a prefix
    (a name ending in `-`) that one of the blocking prefixes subsumes."""
    if label.endswith("-"):
        return any(label.startswith(prefix) for prefix in BLOCKING_PREFIXES)
    if label == BASELINE_RAISE_LABEL:
        return False
    return label in BLOCKING_EXACT or label.startswith(BLOCKING_PREFIXES)


def hold_name(label):
    """`(record id, head prefix or None)` of a merge hold's label, or None."""
    match = _HOLD_NAME_RE.fullmatch(label)
    return (int(match[1]), match[2]) if match else None


def holds_naming(labels, head):
    """The merge-hold labels that do not refuse `head` by their names: every
    label of a hold that has one for `head` and none that names no head."""
    named = {label: name for label in labels if (name := hold_name(label))}
    here = {record for record, bound in named.values()
            if bound and str(head or "").startswith(bound)}
    waiting = {record for record, bound in named.values() if not bound}
    return {label for label, (record, _) in named.items() if record in here - waiting}


def label_block_reason(labels, smoke_waits=False, head=None):
    """None when the label set admits a grant of `head`, else the first refusing
    reason. `head` is the commit the merge would pin; without it a merge hold
    bound to a head refuses like any other.
    A `fleet:needs-<host>-smoke` label is debt that rides onto the merged PR
    unless `smoke_waits`, the lane's opt-in to leave such a PR alone."""
    names = [str(x) for x in labels]
    if REQUIRED_LABEL not in names:
        return f"missing {REQUIRED_LABEL}"
    admitted = {REQUIRED_LABEL, BASELINE_RAISE_LABEL} | holds_naming(names, head)
    for name in sorted(names):
        if name in admitted:
            continue
        if name in BLOCKING_EXACT:
            return f"blocked by label {name}"
        if name.startswith(BLOCKING_PREFIXES):
            return f"blocked by label {name}"
        if smoke_waits and is_smoke_debt(name):
            return f"smoke still owed ({name}; FLEET_AUTOMERGE_SMOKE_DEBT=wait)"
    return None


@dataclass(frozen=True)
class Enablement:
    classes: frozenset
    hold_secs: int
    problems: tuple
    repos: frozenset = frozenset()  # repo keys (engine | game) the lane may merge in
    authors: frozenset = frozenset()  # lower-cased lane accounts; empty = the repo owner
    smoke_waits: bool = False       # the lane leaves a PR alone while smoke is owed
    trial_enabled: bool = True      # the lane reads the head merged onto master's tip
    master_red_through: bool = False  # a suite incident holds only a PR that adds a failure
    revert_minutes: int = 0

    @property
    def enabled(self):
        return bool(self.classes)


_ASSIGN_RE = re.compile(r"^\s*(?:export\s+)?([A-Z_][A-Z0-9_]*)=(.*)$")
_VALUE_RE = re.compile(r"""(?:"([^"]*)"|'([^']*)'|([^\s'"]*))(?:\s+#.*|\s*)""")


def parse_conf_text(text):
    """The `NAME=value` assignments of a bash-sourceable conf, last one wins.
    A value is one quoted string or one bare word, optionally followed by
    whitespace and a `# comment`. Anything else — an unterminated quote, text
    glued to a closing quote, a second word — maps to None: bash would not read
    the value as written, so callers treat it as malformed."""
    values = {}
    for line in text.splitlines():
        m = _ASSIGN_RE.match(line)
        if not m or line.lstrip().startswith("#"):
            continue
        v = _VALUE_RE.fullmatch(m.group(2))
        values[m.group(1)] = next((g for g in v.groups() if g is not None), "") if v else None
    return values


def _tokens(values, name, noun, known, problems):
    raw = values.get(name, "")
    if raw is None:
        problems.append(f"{name} is malformed (not one quoted or bare word)")
        return set()
    tokens = {t for t in re.split(r"[,\s]+", raw) if t}
    for token in sorted(tokens - set(known)):
        problems.append(f"{name} names unknown {noun} {token!r}")
    return tokens


def _logins(values, name, problems):
    raw = values.get(name, "")
    if raw is None:
        problems.append(f"{name} is malformed (not one quoted or bare word)")
        return set()
    tokens = {t for t in re.split(r"[,\s]+", raw) if t}
    for token in sorted(t for t in tokens if not _LOGIN_RE.fullmatch(t)):
        problems.append(f"{name} names {token!r}, which is not an account login")
    return {t.lower() for t in tokens}


def read_enablement(conf_path):
    """The lane's configuration from the daemon's conf file alone. A missing,
    unreadable or malformed file enables nothing; a malformed hold, repo list
    account list, trial switch or red-master policy also enables nothing, because the
    knobs are read as one contract. `FLEET_AUTOMERGE_REPOS` unset or empty means the engine repo
    alone; `FLEET_AUTOMERGE_AUTHORS` unset or empty means each repository's
    owner (`lane_authors`); `FLEET_AUTOMERGE_SMOKE_DEBT` is `merge` (the
    default: smoke debt never holds a merge) or `wait`.
    `FLEET_AUTOMERGE_TRIAL` is `on` by default and accepts only `on` or `off`.
    `FLEET_AUTOMERGE_MASTER_RED` is `through` (the default: a suite incident
    holds only a PR whose trial adds a failure) or `hold`."""
    problems = []
    try:
        with open(conf_path, encoding="utf-8") as f:
            values = parse_conf_text(f.read())
    except OSError as exc:
        return Enablement(frozenset(), 0, (f"conf unreadable: {exc.strerror or exc}",))
    classes = _tokens(values, "FLEET_AUTOMERGE_CLASSES", "class", KNOWN_CLASSES, problems)
    repos = _tokens(values, "FLEET_AUTOMERGE_REPOS", "repo", KNOWN_REPOS, problems)
    authors = _logins(values, "FLEET_AUTOMERGE_AUTHORS", problems)
    smoke_raw = values.get("FLEET_AUTOMERGE_SMOKE_DEBT", "")
    if smoke_raw is None:
        problems.append("FLEET_AUTOMERGE_SMOKE_DEBT is malformed (not one quoted or bare word)")
    elif smoke_raw not in ("", *SMOKE_DEBT_POLICIES):
        problems.append(f"FLEET_AUTOMERGE_SMOKE_DEBT is not merge or wait: {smoke_raw!r}")
    hold_raw = values.get("FLEET_AUTOMERGE_HOLD_SECS", "0")
    hold_raw = "0" if hold_raw == "" else hold_raw
    hold = 0
    if hold_raw is None:
        problems.append("FLEET_AUTOMERGE_HOLD_SECS is malformed (not one quoted or bare word)")
    elif hold_raw.isdigit():
        hold = int(hold_raw)
    else:
        problems.append(f"FLEET_AUTOMERGE_HOLD_SECS is not a non-negative integer: {hold_raw!r}")
    trial_raw = values.get("FLEET_AUTOMERGE_TRIAL", "on")
    if trial_raw is None:
        problems.append("FLEET_AUTOMERGE_TRIAL is malformed (not one quoted or bare word)")
    elif trial_raw not in ("on", "off"):
        problems.append(f"FLEET_AUTOMERGE_TRIAL is not on or off: {trial_raw!r}")
    red_raw = values.get("FLEET_AUTOMERGE_MASTER_RED", "through")
    if red_raw is None:
        problems.append("FLEET_AUTOMERGE_MASTER_RED is malformed (not one quoted or bare word)")
    elif red_raw not in MASTER_RED_POLICIES:
        problems.append(f"FLEET_AUTOMERGE_MASTER_RED is not through or hold: {red_raw!r}")
    minutes = values.get("FLEET_MASTER_RED_REVERT_MINS", "60")
    if not minutes or not minutes.isascii() or not minutes.isdecimal():
        problems.append("FLEET_MASTER_RED_REVERT_MINS must be whole, non-negative minutes")
    if problems:
        return Enablement(frozenset(), 0, tuple(problems))
    return Enablement(frozenset(classes), hold, (), frozenset(repos) or DEFAULT_REPOS,
                      frozenset(authors), smoke_raw == "wait", trial_raw != "off",
                      red_raw == "through", int(minutes))
