#!/usr/bin/env bash
# Tests for fleet-plan-lint — the deterministic structural lint of a `## Plan`
# comment (the cheap first half of plan-review). fleet-plan-lint shells out to
# `gh` from a python subprocess, so gh is mocked via a PATH-shim fake (a bash
# gh() function would not be seen by the subprocess).
#
# Pins the hard-fail vs warn-vs-pass contract:
#   exit 0 = structure sound (warnings allowed)   exit 1 = hard fail (bounce)

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
LINT="$SCRIPT_DIR/fleet-plan-lint"
[[ -x "$LINT" ]] || { echo "test setup: fleet-plan-lint not executable at $LINT" >&2; exit 1; }

PASS=0; FAIL=0
TMPROOT=$(mktemp -d)
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
ok()  { PASS=$((PASS + 1)); echo "  ok: $1"; }
bad() { FAIL=$((FAIL + 1)); echo "  FAIL: $1"; }
assert_exit() {
    local actual="$1" expected="$2" msg="$3"
    if [[ "$actual" -eq "$expected" ]]; then ok "$msg"; else bad "$msg (expected $expected, got $actual)"; fi
}

# Canned fixtures: one ## Plan comment per issue number, keyed in the fake gh.
GOOD_PLAN='## Plan: good

- **Model:** opus

### Scope
do the thing

### Approach
verified current state via grep; one approach: edit foo.cpp then bar.cpp

### Affected files
- foo.cpp

### Acceptance criteria
builds + tests

### Gotchas
none'

# PATH-shim fake gh: emits {"title":...,"comments":[{"body":...}]} per issue.
# A fixture comment that names no association is sent as the owner's.
# The fixture is read from $GOOD_PLAN at runtime (quoted heredoc — no expansion).
export GOOD_PLAN
mkdir -p "$TMPROOT/bin"
cat > "$TMPROOT/bin/gh" <<'PYEOF'
#!/usr/bin/env python3
import json, os, sys
args = sys.argv[1:]
num = None
for i, a in enumerate(args):
    if a == "view" and i + 1 < len(args):
        num = args[i + 1]
GOOD = os.environ["GOOD_PLAN"]
DEFER = GOOD.replace("one approach: edit foo.cpp then bar.cpp",
                     "decide during implementation whether to edit foo or bar")
SPIKE = GOOD.replace("one approach: edit foo.cpp then bar.cpp",
                     "investigation spike - decide during investigation")
# A mechanism-lever premise (cost/path-dominance claim) with no
# measurement citation should warn; the same plan citing a disarm probe should not.
LEVER = GOOD.replace("one approach: edit foo.cpp then bar.cpp",
                     "the cost is dominated by the resolve loop; one approach: edit foo.cpp")
LEVER_CITED = LEVER.replace("dominated by the resolve loop",
                            "dominated by the resolve loop, confirmed by a disarm probe")
# Synonym-headed plan: core sections worded naturally instead of leading
# with the literal token. Must pass.
SYNONYM = '''## Plan: synonym headings

- **Model:** sonnet

### Files / modules
foo.cpp, bar.cpp

### Committed approach - one approach, picked
verified current state via grep; edit foo.cpp then bar.cpp

### Acceptance tests (positive-fire)
builds + tests

### Gotchas
none'''
# Negative control: a real Approach section but no Scope-concept and no
# Acceptance-concept heading anywhere -- must still hard-fail (missing_core >= 2).
NO_SCOPE_NO_ACCEPTANCE = '''## Plan: negative control

- **Model:** sonnet

### Approach
verified current state via grep; one approach: edit foo.cpp

### Notes
none'''
# Imperative-mood fork — a fork phrased as an instruction to the
# implementer, matching none of the self-describing DEFER phrases. Pinned
# verbatim from a live Gotchas section; do not re-derive this fixture from
# the source issue live — it may have since been replanned or closed.
FORK_WHETHER = GOOD.replace(
    "### Gotchas\nnone",
    "### Gotchas\n"
    "- **`fleet:needs-gl-host` is valid on PRs too** (`fleet-claim` amending-claim\n"
    "  path, #2524). Check whether the narrowed predicate should apply there as well\n"
    "  or only to issue claims; decide explicitly rather than by omission.")
# Negative fixture (acceptance criteria #3): a plain confirmation ("check
# whether the build is green") names no alternative ("or Y") and must not fire.
FORK_WHETHER_NEGATIVE = GOOD.replace(
    "one approach: edit foo.cpp then bar.cpp",
    "check whether the build is green; one approach: edit foo.cpp then bar.cpp")
# investigation-spike downgrade must still apply to the new fork form (acceptance
# criteria #4).
FORK_WHETHER_SPIKE = FORK_WHETHER.replace(
    "## Plan: good", "## Plan: investigation spike - fork")
# either/or fork named in Approach, with a hedging modal ("could") signaling an
# undecided choice -- must hard-fail.
EITHER_OR_MODAL = GOOD.replace(
    "one approach: edit foo.cpp then bar.cpp",
    "the fix could either rewrite foo.cpp or patch bar.cpp instead")
# either/or describing already-settled, declarative branches (no hedging
# modal) -- a naive either/or check with no modal present false-fires on
# this shape in real plan corpora -- must NOT fire.
EITHER_OR_DECLARATIVE = GOOD.replace(
    "one approach: edit foo.cpp then bar.cpp",
    "one approach: edit foo.cpp then bar.cpp. Either the reader retries or the "
    "writer backs off, per the existing protocol")
# either/or + modal outside Approach/Gotchas (in Acceptance) -- scoped out,
# must NOT fire.
EITHER_OR_ACCEPTANCE = GOOD.replace(
    "### Acceptance criteria\nbuilds + tests",
    "### Acceptance criteria\ntest could pass either the fast path or the slow path assertion")
# The imperative-mood fork is scoped to Approach/Gotchas for the same reason,
# pinned by two false-positive shapes an unscoped scan hits:
#   (1) a QA-style acceptance criterion naming a pass/fail alternative, the
#       direct mirror of EITHER_OR_ACCEPTANCE;
FORK_WHETHER_ACCEPTANCE = GOOD.replace(
    "### Acceptance criteria\nbuilds + tests",
    "### Acceptance criteria\n"
    "1. Check whether the fix resolves the crash or introduces a new regression.\n"
    "2. Build is green.")
#   (2) a settled decision tree stated outside Approach/Gotchas, pinned
#       verbatim from a real "Architect decision" section -- the "or" is a
#       parenthetical sub-clause of the thing being checked and BOTH branches
#       are already decided, so it is declarative, not a live fork. This is
#       also what makes the scoping an ALLOWLIST (fire only in
#       Approach/Gotchas) rather than an Acceptance-only exclusion, which
#       would leave this shape firing.
FORK_WHETHER_OTHER_SECTION = GOOD.replace(
    "### Gotchas\nnone",
    "### Gotchas\nnone\n\n"
    "### Architect decision\n"
    "FIRST check whether a main-layout texture containing detached caster depth\n"
    "already exists at BAKE time (or can be cheaply made available there). If yes,\n"
    "bake that -- zero new resolve passes. If not, add ONE dedicated resolve.")
# In-scope positive for the OTHER arm of the scope predicate: the
# FORK_WHETHER fixture sits in Gotchas, so without this one the "approach"
# keyword arm ships unexercised and a future narrowing of the keyword set
# goes uncaught.
FORK_WHETHER_APPROACH = GOOD.replace(
    "one approach: edit foo.cpp then bar.cpp",
    "check whether the predicate should apply to foo.cpp as well or only to bar.cpp")
# Plan-exclusion guard: the mandatory "## Plan: <title>" heading is the
# ONLY heading here that could match the Decisions concept -- Scope + Acceptance
# concepts are present, no Decisions/Approach-shaped heading. "plan" is
# deliberately NOT a Decisions synonym, so Decisions must report missing (single
# missing core -> warn, exit 0), never vacuously match. Guards a future
# synonym-set edit that re-adds "plan" (which would silently satisfy the concept
# for every plan comment).
PLAN_ONLY_NO_APPROACH = '''## Plan: plan-heading only

- **Model:** sonnet

### Scope
verified current state via grep; foo.cpp

### Affected files
foo.cpp

### Acceptance criteria
builds + tests

### Gotchas
none'''
# A "## Plan review" verdict comment shares the same startswith("## Plan")
# prefix as the plan itself but has no core sections, so a naive plans[-1]
# selection would hard-fail a plan that already PASSed.
REVIEW_PASS = "## Plan review — #111 (opus-reviewer)\n\nfleet-plan-lint PASS. Looks sound."
REVIEW_BOUNCE = "## Plan review — not sound, back to `fleet:needs-plan`\n\nMissing acceptance criteria."
SKELETAL_REPLAN_SEED = "## Plan: skeletal re-plan seed\n\nwe should do it somehow"
REVIEW_ONLY = "## Plan review — #113 (opus-reviewer)\n\nfleet-plan-lint PASS. Looks sound."

# The deferred-approach phrase checks (DEFER list, TBD, "likely
# suspects") and the fork checks must read PROSE, not raw text — a plan that
# NAMES one of these phrases as data (a test-corpus row, a rejected
# alternative, a fenced-block literal) is the opposite of a deferred decision.
#
# 123 — pinned VERBATIM from a real "## Plan" comment's Acceptance section (do
# not re-fetch the source issue live; its plan may be replanned or closed by
# the time this suite runs). It carries the hardest real-world case: a code
# span crossing a soft line break ("`either opus or\n  sonnet`") immediately
# before the single-line span containing the placeholder literal ("`TBD`") --
# a naive per-line stripper fails to resolve that soft-line-break desync.
CODE_SPAN_LITERAL = GOOD.replace(
    "### Acceptance criteria\nbuilds + tests",
    "### Acceptance criteria\n"
    "- **Corpus file `test_model_field.py`**, modeled on `test_blocked_by.py`, with\n"
    "  at least these ten rows and their expected `declared_class`: plain →\n"
    "  `sonnet`; backticked → `sonnet`; bracketed → `sonnet`; list-item → `sonnet`;\n"
    "  suggested-alias → `sonnet`; qualified (`sonnet (escalate to opus …)`) →\n"
    "  `sonnet`; plain-fable → `fable`; absent → `None`; prose-two (`either opus or\n"
    "  sonnet`) → `opus`; no-token (`TBD`) → `None`.")
# 124/125/126 are word-identical twins of the same DEFER phrase, differing
# only in markup, so the arms isolate markup-stripping from phrase-matching.
DEFER_IN_FENCE = GOOD.replace(
    "### Approach\nverified current state via grep; one approach: edit foo.cpp then bar.cpp",
    "### Approach\nverified current state via grep; one approach: edit foo.cpp then bar.cpp\n\n"
    "```\nwe will decide later once we know more\n```")
DEFER_IN_BACKTICKS = GOOD.replace(
    "### Approach\nverified current state via grep; one approach: edit foo.cpp then bar.cpp",
    "### Approach\nverified current state via grep; one approach: edit foo.cpp then bar.cpp\n\n"
    "See `we will decide later once we know more` for the rejected alternative.")
DEFER_PROSE_CONTROL = GOOD.replace(
    "### Approach\nverified current state via grep; one approach: edit foo.cpp then bar.cpp",
    "### Approach\nverified current state via grep; one approach: edit foo.cpp then bar.cpp\n\n"
    "we will decide later once we know more, in running prose with no code markup.")
# 127 — the placeholder literal inside a double-backtick span that itself
# contains single-backtick spans: the property a naive stripper (that does
# not implement CommonMark's run-length closing rule) gets wrong.
DOUBLE_BACKTICK_SPAN = GOOD.replace(
    "### Approach\nverified current state via grep; one approach: edit foo.cpp then bar.cpp",
    "### Approach\nverified current state via grep; one approach: edit foo.cpp then bar.cpp\n\n"
    "The empty case maps via `` `TBD` maps to `None` `` in the lookup table.")
# 128 — one stray, unpartnered backtick followed by a blank line, then a real
# deferred phrase in running prose, then a normal code span further on. Pins
# the blank-line bound: without it, a lazy unbounded pairing could swallow
# everything (including the deferred phrase) between the stray backtick and
# the next real backtick, making every plan PASS regardless of content.
UNBALANCED_BACKTICK = GOOD.replace(
    "### Approach\nverified current state via grep; one approach: edit foo.cpp then bar.cpp",
    "### Approach\nverified current state via grep; one approach: edit foo.cpp then bar.cpp\n\n"
    "This uses a single ` stray backtick with no partner on this line.\n\n"
    "We will decide later once results come in. See `foo.cpp` for reference.")
# 129/130 — the same imperative-mood fork sentence (word-identical to the
# FORK_WHETHER_APPROACH hard-fail arm) inside a fenced code block, so the
# fork-check seam must also read code-stripped prose. 130 uses a 4-backtick
# fence to pin the run-length-aware FENCE_RE: a fence matcher hardcoded to
# exactly 3 backticks fails to close a 4+ backtick fence and would leave
# this arm hard-failing.
FORK_IN_FENCE = GOOD.replace(
    "### Approach\nverified current state via grep; one approach: edit foo.cpp then bar.cpp",
    "### Approach\nverified current state via grep; one approach: edit foo.cpp then bar.cpp\n\n"
    "```\ncheck whether the predicate should apply to foo.cpp as well or only to bar.cpp\n```")
FORK_IN_LONG_FENCE = GOOD.replace(
    "### Approach\nverified current state via grep; one approach: edit foo.cpp then bar.cpp",
    "### Approach\nverified current state via grep; one approach: edit foo.cpp then bar.cpp\n\n"
    "````\ncheck whether the predicate should apply to foo.cpp as well or only to bar.cpp\n````")
# Intent-plan shape (PLANNING-PROTOCOL step 2): Decisions instead of Approach,
# no Approach sketch at all. Must pass with NO missing-core warn — Decisions
# satisfies the middle core concept.
INTENT_PLAN = '''## Plan: intent shape

- **Model:** opus

### Scope
make the resolve loop cheap

### Verified current state
measured via the existing per-system timer rows

### Decisions
public name stays FooBar; bar.cpp rewrite is out of scope (rejected: too broad)

### Affected files
- foo.cpp

### Acceptance criteria
perf probe fires with count > 0

### Gotchas
none'''
# A live fork hiding in the intent template's own Decisions section must still
# hard-fail — the fork matchers' scope includes the plural "decisions" heading
# but not the singular.
FORK_IN_DECISIONS = INTENT_PLAN.replace(
    "public name stays FooBar; bar.cpp rewrite is out of scope (rejected: too broad)",
    "check whether the predicate should apply to foo.cpp as well or only to bar.cpp")
# Lightweight-plan signals (warn-only). LONG_PLAN pads a sound plan past the
# ~150-line budget; PARK_IN_GOTCHAS scripts a park over surface movement in a
# design section; PARK_IN_PHASE0 puts the same words in a phase-0 bail path,
# which is exempt by section scoping.
LONG_PLAN = GOOD + "\n\n### Context\n" + "\n".join(f"- context line {i}" for i in range(160))
PARK_IN_GOTCHAS = GOOD.replace(
    "### Gotchas\nnone",
    "### Gotchas\n- The pickup recheck: if an open PR touches foo.cpp, release the claim and add `fleet:needs-human`.")
PARK_IN_PHASE0 = GOOD.replace(
    "### Gotchas\nnone",
    "### Gotchas\nnone\n\n### Phase 0\nBail: comment the reading, release the claim, and add `fleet:needs-human`.")
MISSING_COMMANDS = GOOD.replace(
    "### Acceptance criteria\nbuilds + tests",
    "### Acceptance criteria\n- `fleet-does-not-exist` and `scripts/does_not_exist.py` report clean")
TRACKED_COMMANDS = GOOD.replace(
    "### Acceptance criteria\nbuilds + tests",
    "### Acceptance criteria\n- `fleet-plan-lint` checks `scripts/fleet/fleet-plan-lint`")
FLAT_RATCHET = GOOD.replace(
    "### Acceptance criteria\nbuilds + tests",
    "### Acceptance criteria\n- `python3 scripts/lint_instruction_size.py` passes")
AGAINST_RATCHET = GOOD.replace(
    "### Acceptance criteria\nbuilds + tests",
    "### Acceptance criteria\n- `python3 scripts/lint_instruction_size.py --against origin/master` passes")
MISPLACED_CONTROL = GOOD.replace(
    "### Acceptance criteria\nbuilds + tests",
    "### Acceptance criteria\n- `render-verify --all --record-control` passes on the PR head")
ROUTED_CONTROL = GOOD.replace(
    "### Acceptance criteria\nbuilds + tests",
    "### Acceptance criteria\n- `render-verify --all --record-control` runs on master after the merge")
EXCLUDED_WORKFLOW = GOOD.replace(
    "### Affected files\n- foo.cpp",
    "### Affected files\n- `docs/agents/PLANNING-PROTOCOL.md`").replace(
    "### Acceptance criteria\nbuilds + tests",
    "### Acceptance criteria\n- The Perf Gate workflow is green")
MATCHED_WORKFLOW = GOOD.replace(
    "### Affected files\n- foo.cpp",
    "### Affected files\n- `engine/render/src/example.cpp`").replace(
    "### Acceptance criteria\nbuilds + tests",
    "### Acceptance criteria\n- The Perf Gate workflow is green")
FENCED_COMMAND_SHAPES = GOOD.replace(
    "### Acceptance criteria\nbuilds + tests",
    "### Acceptance criteria\nCommands rejected from this plan:\n\n"
    "```\nfleet-does-not-exist\npython3 scripts/lint_instruction_size.py passes\n"
    "render-verify --record-control\nThe Perf Gate workflow is green\n```")
REJECTED_COMMAND_SHAPES = GOOD.replace(
    "### Acceptance criteria\nbuilds + tests",
    "### Acceptance criteria\n"
    "- Rejected alternative:\n  `fleet-does-not-exist`\n"
    "- Rejected alternative: `python3 scripts/lint_instruction_size.py` passes\n"
    "- Rejected alternative: `render-verify --record-control`\n"
    "- Rejected alternative: the Perf Gate workflow is green")
EVIDENCE_SCOPE_QUIET = GOOD.replace(
    "## Plan: good", "## Plan: validate acceptance commands with fleet-lint").replace(
    "### Acceptance criteria\nbuilds + tests",
    "### Acceptance criteria\n- CI runs through `.github/workflows/fleet-tests.yml`")
GATED_AFFECTED = GOOD.replace(
    "### Affected files\n- foo.cpp",
    "### Affected files\n"
    "- `.claude/commands/role-worker.md` - one sentence\n"
    "- `.claude/agents/foo.md` - one sentence\n"
    "- `.claude/skills/foo/SKILL.md` - one sentence\n"
    "- `foo.cpp`")
GATED_UNNORMALIZED = GOOD.replace(
    "### Affected files\n- foo.cpp",
    "### Affected files\n"
    "- `.claude/commands/../commands/role-worker.md` - one sentence\n"
    "- `./.claude/commands/role-worker.md` - the same file again\n"
    "- `docs/../.claude//agents/foo.md` - one sentence\n"
    "- `.claude/agents/../rules/comments.md` - resolves outside the gate")
GATED_BACKSLASH = GOOD.replace(
    "### Affected files\n- foo.cpp",
    "### Affected files\n- `.claude\\commands\\role-worker.md` - one sentence\n- `foo.cpp`")
NON_GATED_CLAUDE = GOOD.replace(
    "### Affected files\n- foo.cpp",
    "### Affected files\n- `.claude/rules/comments.md` - one sentence\n- `foo.cpp`")
GATED_IN_PROSE = GOOD.replace(
    "### Gotchas\nnone",
    "### Gotchas\nDo not touch .claude/commands/role-worker.md.")
F = {
  "100": {"title": "sound task", "comments": [{"body": GOOD}]},
  "101": {"title": "defer task", "comments": [{"body": DEFER}]},
  "102": {"title": "no plan", "comments": [{"body": "just a normal comment, no plan here"}]},
  "9901": {"title": "outside plan only", "comments": [{"body": GOOD, "authorAssociation": "NONE"}]},
  "9902": {"title": "outside plan after ours", "comments": [
      {"body": GOOD, "authorAssociation": "OWNER"},
      {"body": "## Plan: skeletal\n\nwe should do it somehow", "authorAssociation": "CONTRIBUTOR"}]},
  "9903": {"title": "a collaborator's plan", "comments": [{"body": GOOD, "authorAssociation": "COLLABORATOR"}]},
  "103": {"title": "skeletal", "comments": [{"body": "## Plan: skeletal\n\nwe should do it somehow"}]},
  "104": {"title": "investigation spike for X", "comments": [{"body": SPIKE}]},
  "9904": {"title": "investigation spike for X", "author": {"login": "jakildev"}, "comments": [{"body": DEFER}]},
  "9905": {"title": "investigation spike for X", "author": {"login": "someone-else"}, "comments": [{"body": DEFER}]},
  "9906": {"title": "investigation spike for X", "comments": [{"body": DEFER}]},
  "105": {"title": "tbd task", "comments": [{"body": GOOD + "\n\nopen question: TBD"}]},
  "106": {"title": "lever task", "comments": [{"body": LEVER}]},
  "107": {"title": "lever cited task", "comments": [{"body": LEVER_CITED}]},
  "108": {"title": "synonym headings task", "comments": [{"body": SYNONYM}]},
  "109": {"title": "negative control task", "comments": [{"body": NO_SCOPE_NO_ACCEPTANCE}]},
  "110": {"title": "plan-exclusion guard task", "comments": [{"body": PLAN_ONLY_NO_APPROACH}]},
  "111": {"title": "reviewed plan task", "comments": [{"body": GOOD}, {"body": REVIEW_PASS}]},
  "112": {"title": "re-planned after bounce task", "comments": [
      {"body": SKELETAL_REPLAN_SEED}, {"body": REVIEW_BOUNCE}, {"body": GOOD}]},
  "113": {"title": "review only, no plan task", "comments": [{"body": REVIEW_ONLY}]},
  "114": {"title": "imperative-mood fork task", "comments": [{"body": FORK_WHETHER}]},
  "115": {"title": "whether-no-or negative control task", "comments": [{"body": FORK_WHETHER_NEGATIVE}]},
  "116": {"title": "investigation spike for fork", "comments": [{"body": FORK_WHETHER_SPIKE}]},
  "117": {"title": "either/or modal task", "comments": [{"body": EITHER_OR_MODAL}]},
  "118": {"title": "either/or declarative task", "comments": [{"body": EITHER_OR_DECLARATIVE}]},
  "119": {"title": "either/or in acceptance task", "comments": [{"body": EITHER_OR_ACCEPTANCE}]},
  "120": {"title": "fork-whether in acceptance task", "comments": [{"body": FORK_WHETHER_ACCEPTANCE}]},
  "121": {"title": "fork-whether outside approach/gotchas task", "comments": [{"body": FORK_WHETHER_OTHER_SECTION}]},
  "122": {"title": "fork-whether in approach task", "comments": [{"body": FORK_WHETHER_APPROACH}]},
  "123": {"title": "code-span literal task", "comments": [{"body": CODE_SPAN_LITERAL}]},
  "124": {"title": "defer in fence task", "comments": [{"body": DEFER_IN_FENCE}]},
  "125": {"title": "defer in backticks task", "comments": [{"body": DEFER_IN_BACKTICKS}]},
  "126": {"title": "defer prose control task", "comments": [{"body": DEFER_PROSE_CONTROL}]},
  "127": {"title": "double backtick span task", "comments": [{"body": DOUBLE_BACKTICK_SPAN}]},
  "128": {"title": "unbalanced backtick task", "comments": [{"body": UNBALANCED_BACKTICK}]},
  "129": {"title": "fork in fence task", "comments": [{"body": FORK_IN_FENCE}]},
  "130": {"title": "fork in long fence task", "comments": [{"body": FORK_IN_LONG_FENCE}]},
  "131": {"title": "intent-plan shape task", "comments": [{"body": INTENT_PLAN}]},
  "132": {"title": "fork in decisions task", "comments": [{"body": FORK_IN_DECISIONS}]},
  "133": {"title": "long plan task", "comments": [{"body": LONG_PLAN}]},
  "134": {"title": "park in gotchas task", "comments": [{"body": PARK_IN_GOTCHAS}]},
  "135": {"title": "park in phase 0 task", "comments": [{"body": PARK_IN_PHASE0}]},
  "136": {"title": "missing commands task", "comments": [{"body": MISSING_COMMANDS}]},
  "137": {"title": "tracked commands task", "comments": [{"body": TRACKED_COMMANDS}]},
  "138": {"title": "flat ratchet task", "comments": [{"body": FLAT_RATCHET}]},
  "139": {"title": "against ratchet task", "comments": [{"body": AGAINST_RATCHET}]},
  "140": {"title": "misplaced control task", "comments": [{"body": MISPLACED_CONTROL}]},
  "141": {"title": "routed control task", "comments": [{"body": ROUTED_CONTROL}]},
  "142": {"title": "excluded workflow task", "comments": [{"body": EXCLUDED_WORKFLOW}]},
  "143": {"title": "matched workflow task", "comments": [{"body": MATCHED_WORKFLOW}]},
  "144": {"title": "fenced command shapes task", "comments": [{"body": FENCED_COMMAND_SHAPES}]},
  "145": {"title": "rejected command shapes task", "comments": [{"body": REJECTED_COMMAND_SHAPES}]},
  "146": {"title": "command evidence scope task", "comments": [{"body": EVIDENCE_SCOPE_QUIET}]},
  "147": {"title": "gated affected files task", "comments": [{"body": GATED_AFFECTED}]},
  "148": {"title": "non-gated claude path task", "comments": [{"body": NON_GATED_CLAUDE}]},
  "149": {"title": "gated path in prose task", "comments": [{"body": GATED_IN_PROSE}]},
  "150": {"title": "unnormalized gated path task", "comments": [{"body": GATED_UNNORMALIZED}]},
  "151": {"title": "backslash gated path task", "comments": [{"body": GATED_BACKSLASH}]},
}
if log := os.environ.get("GH_CALL_LOG"):
    with open(log, "a", encoding="utf-8") as output:
        print("gh called", file=output)
if fixture := os.environ.get("GH_PLAN_FIXTURE"):
    with open(fixture, encoding="utf-8") as plan_file:
        F["8800"] = {"title": "fixture", "comments": [{"body": plan_file.read()}]}
    F["8800"]["comments"].append({"body": GOOD, "authorAssociation": "NONE"})
view = F.get(num, {"title": "missing", "comments": []})
for comment in view["comments"]:
    comment.setdefault("authorAssociation", "OWNER")
print(json.dumps(view))
PYEOF
chmod +x "$TMPROOT/bin/gh"
# Native-Windows twin: fleet-plan-lint invokes `gh` from PYTHON (subprocess),
# and a native-Windows python3 (os.name == "nt", the mingw64 build the windows
# fleet host ships) cannot exec an extensionless shebang script — PATH lookup
# falls through to the REAL gh.exe and the test silently lints live GitHub
# issues (measured: 22 baseline failures, every one "no ## Plan comment
# found"). A .bat twin is what Windows PATH resolution finds; MSYS converts
# $TMPROOT/bin to a Windows PATH entry when exec'ing native binaries. Inert on
# POSIX hosts (nothing resolves *.bat).
cat > "$TMPROOT/bin/gh.bat" <<'BATEOF'
@echo off
python3 "%~dp0gh" %*
BATEOF
export PATH="$TMPROOT/bin:$PATH"

echo "fleet-plan-lint tests"

set +e
"$LINT" 100 >/dev/null 2>&1; assert_exit $? 0 "sound plan -> exit 0"
"$LINT" 101 >/dev/null 2>&1; assert_exit $? 1 "deferred-approach phrase -> hard fail"
"$LINT" 102 >/dev/null 2>&1; assert_exit $? 1 "no ## Plan comment -> hard fail"
"$LINT" 9901 >/dev/null 2>&1; assert_exit $? 1 "a sound plan an outside account posted is no plan -> hard fail"
"$LINT" 9902 >/dev/null 2>&1; assert_exit $? 0 "a later plan from an outside account does not replace ours -> exit 0"
"$LINT" 9903 >/dev/null 2>&1; assert_exit $? 0 "a collaborator's plan counts -> exit 0"
"$LINT" 103 >/dev/null 2>&1; assert_exit $? 1 "skeletal (missing core sections) -> hard fail"
"$LINT" 104 >/dev/null 2>&1; assert_exit $? 0 "investigation spike: defer phrase downgraded to warn -> exit 0"
"$LINT" 9904 >/dev/null 2>&1; assert_exit $? 0 "investigation spike named only in the owner's title still downgrades -> exit 0"
"$LINT" 9905 >/dev/null 2>&1; assert_exit $? 1 "an outside account's title downgrades nothing -> exit 1"
"$LINT" 9906 >/dev/null 2>&1; assert_exit $? 1 "a title with no author downgrades nothing -> exit 1"
"$LINT" 105 >/dev/null 2>&1; assert_exit $? 1 "TBD in plan -> hard fail"
pass_out=$("$LINT" 100 2>&1 || true)
case "$pass_out" in *"PASS #100"*) ok "sound plan prints PASS line";; *) bad "sound PASS line missing: [$pass_out]";; esac
defer_out=$("$LINT" 101 2>&1 || true)
case "$defer_out" in *deferred-approach*) ok "defer fail names the phrase";; *) bad "defer phrase not named: [$defer_out]";; esac
# Mechanism-lever premise without a measurement citation: warn fires, exit still 0.
"$LINT" 106 >/dev/null 2>&1; assert_exit $? 0 "mechanism-lever w/o citation -> exit 0 (warn only)"
lever_out=$("$LINT" 106 2>&1 || true)
case "$lever_out" in *"mechanism-lever language"*) ok "mechanism-lever warn fires";; *) bad "mechanism-lever warn missing: [$lever_out]";; esac
# Same plan citing a disarm probe -> warn suppressed.
"$LINT" 107 >/dev/null 2>&1; assert_exit $? 0 "mechanism-lever w/ citation -> exit 0"
cited_out=$("$LINT" 107 2>&1 || true)
case "$cited_out" in *"mechanism-lever language"*) bad "mechanism-lever warn should be absent when premise cited: [$cited_out]";; *) ok "mechanism-lever warn absent when premise cited";; esac
"$LINT" --repo bogus 100 >/dev/null 2>&1; assert_exit $? 2 "bad --repo -> usage exit 2"
# Concept-based core-section matching: synonym-worded headings pass...
"$LINT" 108 >/dev/null 2>&1; assert_exit $? 0 "synonym-headed plan (#2442-shaped) -> exit 0 (no longer a false positive)"
# ...but a plan genuinely missing two core concepts still hard-fails.
"$LINT" 109 >/dev/null 2>&1; assert_exit $? 1 "missing scope + acceptance concepts -> hard fail (negative control)"
# Plan-exclusion guard — the mandatory "## Plan:" heading must NOT
# vacuously satisfy the Decisions concept (that is why "plan" is excluded from
# its synonym set). Scope + Acceptance present, no Decisions/Approach-shaped
# heading -> single missing core -> warn (exit 0) that names Decisions. If a
# future edit re-adds "plan" to the synonyms, that heading would match,
# missing_core would go empty, and this test would fail to catch it.
"$LINT" 110 >/dev/null 2>&1; assert_exit $? 0 "plan-only (no Decisions heading) -> exit 0 (single missing core = warn)"
plan_excl_out=$("$LINT" 110 2>&1 || true)
case "$plan_excl_out" in *"core section absent"*"Decisions"*) ok "Decisions reported missing (## Plan: heading does not vacuously satisfy it)";; *) bad "Decisions not reported missing — did 'plan' leak into the synonym set? [$plan_excl_out]";; esac
# A "## Plan review" comment must never shadow the plan it reviews.
"$LINT" 111 >/dev/null 2>&1; assert_exit $? 0 "reviewed plan (plan + review comment) -> exit 0 (review not selected)"
review_out=$("$LINT" 111 2>&1 || true)
case "$review_out" in *"missing core sections"*) bad "reviewed plan hard-failed — the review comment shadowed the plan: [$review_out]";; *) ok "reviewed plan does not hard-fail on the review's shape";; esac
# A re-plan posted after a bounce review must still select the NEWEST ## Plan
# comment, skipping over the review in between (acceptance criteria #2).
"$LINT" 112 >/dev/null 2>&1; assert_exit $? 0 "re-plan after bounce review -> exit 0 (newest plan selected, not the skeletal seed or the review)"
# Only a review comment, no ## Plan at all -> must report "no comment found",
# never lint the review's own (non-plan-shaped) body (acceptance criteria #3).
"$LINT" 113 >/dev/null 2>&1; assert_exit $? 1 "review present, no plan -> hard fail"
review_only_out=$("$LINT" 113 2>&1 || true)
case "$review_only_out" in *"no \`## Plan\` comment found"*) ok "review-only reports 'no ## Plan comment found', does not lint the review";; *) bad "review-only did not report the expected message: [$review_only_out]";; esac

# Imperative-mood fork ("check whether X ... or Y" in one sentence),
# pinned verbatim from a live regression instance (acceptance criteria #1).
"$LINT" 114 >/dev/null 2>&1; assert_exit $? 1 "imperative-mood fork (#2820-shaped) -> hard fail"
fork_out=$("$LINT" 114 2>&1 || true)
case "$fork_out" in *"imperative-mood fork"*) ok "imperative-mood fork names itself in the failure";; *) bad "imperative-mood fork message missing: [$fork_out]";; esac
# Negative fixture (acceptance criteria #3): a plain confirmation with no
# named alternative ("or Y") must not fire.
"$LINT" 115 >/dev/null 2>&1; assert_exit $? 0 "'check whether the build is green' (no or-alternative) -> exit 0"
neg_out=$("$LINT" 115 2>&1 || true)
case "$neg_out" in *"imperative-mood fork"*) bad "whether-no-or negative control false-fired: [$neg_out]";; *) ok "whether-no-or negative control does not fire";; esac
# investigation-spike downgrade still applies to the new fork form (acceptance
# criteria #4).
"$LINT" 116 >/dev/null 2>&1; assert_exit $? 0 "investigation spike: imperative-mood fork downgraded to warn -> exit 0"
spike_fork_out=$("$LINT" 116 2>&1 || true)
case "$spike_fork_out" in warn*"imperative-mood fork"*"investigation spike"*) ok "spike fork downgraded to warn, not silently dropped";; *) bad "spike fork warn missing or malformed: [$spike_fork_out]";; esac
# either/or fork named in Approach with a hedging modal -> hard fail.
"$LINT" 117 >/dev/null 2>&1; assert_exit $? 1 "either/or fork w/ modal in Approach -> hard fail"
either_out=$("$LINT" 117 2>&1 || true)
case "$either_out" in *"either/or fork"*) ok "either/or fork names itself in the failure";; *) bad "either/or fork message missing: [$either_out]";; esac
# either/or describing already-settled, declarative branches (no hedging
# modal) -- a naive either/or check with no modal present false-fires on
# this shape in real plan corpora -- must not fire.
"$LINT" 118 >/dev/null 2>&1; assert_exit $? 0 "either/or declarative (no modal) -> exit 0 (corpus false-positive shape)"
either_decl_out=$("$LINT" 118 2>&1 || true)
case "$either_decl_out" in *"either/or fork"*) bad "either/or declarative false-fired: [$either_decl_out]";; *) ok "either/or declarative does not fire";; esac
# either/or + modal outside Approach/Gotchas (in Acceptance) -- scoped out.
"$LINT" 119 >/dev/null 2>&1; assert_exit $? 0 "either/or + modal in Acceptance -> exit 0 (scoped to Approach/Gotchas only)"
either_acc_out=$("$LINT" 119 2>&1 || true)
case "$either_acc_out" in *"either/or fork"*) bad "either/or in Acceptance false-fired: [$either_acc_out]";; *) ok "either/or in Acceptance correctly out of scope";; esac
# The imperative-mood fork carries the same Approach/Gotchas scoping. Each of
# the following two negatives is a live regression pin, not a restatement of
# the check's shape.
"$LINT" 120 >/dev/null 2>&1; assert_exit $? 0 "imperative-mood fork in Acceptance -> exit 0 (scoped out; mirror of #119)"
fork_acc_out=$("$LINT" 120 2>&1 || true)
case "$fork_acc_out" in *"imperative-mood fork"*) bad "imperative-mood fork in Acceptance false-fired: [$fork_acc_out]";; *) ok "imperative-mood fork in Acceptance correctly out of scope";; esac
# The settled decision tree in a real "Architect decision" section is
# neither Approach/Gotchas nor Acceptance, so only an allowlist scoping
# clears it.
"$LINT" 121 >/dev/null 2>&1; assert_exit $? 0 "imperative-mood fork outside Approach/Gotchas (issue-1596 corpus shape) -> exit 0"
fork_other_out=$("$LINT" 121 2>&1 || true)
case "$fork_other_out" in *"imperative-mood fork"*) bad "imperative-mood fork outside Approach/Gotchas false-fired (corpus regression): [$fork_other_out]";; *) ok "imperative-mood fork outside Approach/Gotchas correctly out of scope";; esac
# ...but the scoping must not go so narrow it stops firing where forks belong:
# in-scope via the "approach" keyword arm (FORK_WHETHER covers "gotcha").
"$LINT" 122 >/dev/null 2>&1; assert_exit $? 1 "imperative-mood fork in Approach -> hard fail (scope predicate's approach arm)"
fork_appr_out=$("$LINT" 122 2>&1 || true)
case "$fork_appr_out" in *"imperative-mood fork"*) ok "imperative-mood fork still fires in Approach after scoping";; *) bad "imperative-mood fork stopped firing in Approach — scoping too narrow: [$fork_appr_out]";; esac

# Phrase-shaped checks (DEFER/TBD/likely-suspects) and the fork
# checks must read code-stripped prose, not raw text.
#
# Acceptance 1 (positive-fire): a live regression, pinned verbatim.
"$LINT" 123 >/dev/null 2>&1; assert_exit $? 0 "TBD as a corpus-row code-span literal (#2833 regression, verbatim) -> exit 0"
code_span_out=$("$LINT" 123 2>&1 || true)
case "$code_span_out" in *"TBD"*) bad "code-span TBD literal false-fired: [$code_span_out]";; *) ok "code-span TBD literal does not fire";; esac
# Acceptance 3: fixtures 124/125 prove the DEFER phrase set is covered as a
# whole (not just the TBD literal), in both fenced and inline-backtick markup.
"$LINT" 124 >/dev/null 2>&1; assert_exit $? 0 "DEFER phrase inside a fenced block -> exit 0"
"$LINT" 125 >/dev/null 2>&1; assert_exit $? 0 "DEFER phrase inside inline backticks -> exit 0"
# Acceptance 2: the word-identical twin in running prose (no markup) still
# hard-fails -- the narrowing is not a blanket disable.
"$LINT" 126 >/dev/null 2>&1; assert_exit $? 1 "DEFER phrase in running prose (word-identical control) -> hard fail"
defer_control_out=$("$LINT" 126 2>&1 || true)
case "$defer_control_out" in *"deferred-approach phrase"*) ok "DEFER prose control still names the phrase";; *) bad "DEFER prose control did not fire: [$defer_control_out]";; esac
# Acceptance 4: the placeholder literal inside a double-backtick span that
# itself contains single-backtick spans -- the run-length CommonMark property
# a naive stripper gets wrong.
"$LINT" 127 >/dev/null 2>&1; assert_exit $? 0 "placeholder literal inside a double-backtick span -> exit 0"
# Acceptance 4: one unpartnered backtick must not swallow the rest of the
# plan across a blank line -- the real deferred phrase after it must still
# hard-fail.
"$LINT" 128 >/dev/null 2>&1; assert_exit $? 1 "unbalanced backtick does not swallow a later deferred phrase across a blank line -> hard fail"
unbalanced_out=$("$LINT" 128 2>&1 || true)
case "$unbalanced_out" in *"deferred-approach phrase"*) ok "deferred phrase after a stray backtick still fires";; *) bad "stray backtick swallowed the deferred phrase (blank-line bound broken): [$unbalanced_out]";; esac
# Acceptance 5: the fork-check seam reads the same stripped prose. 129 pins a
# 3-backtick fence; 130 pins a 4-backtick fence (run-length-aware FENCE_RE) --
# both must clear a sentence that hard-fails in raw prose (fixture 122).
"$LINT" 129 >/dev/null 2>&1; assert_exit $? 0 "imperative-mood fork inside a 3-backtick fence -> exit 0"
"$LINT" 130 >/dev/null 2>&1; assert_exit $? 0 "imperative-mood fork inside a 4-backtick fence -> exit 0 (run-length-aware fence matcher)"
# Intent-plan shape (Decisions core, no Approach at all) -> pass, no
# missing-core warn.
"$LINT" 131 >/dev/null 2>&1; assert_exit $? 0 "intent-plan shape (Decisions, no Approach) -> exit 0"
intent_out=$("$LINT" 131 2>&1 || true)
case "$intent_out" in *"core section absent"*) bad "intent-plan shape flagged a missing core section: [$intent_out]";; *) ok "Decisions satisfies the middle core concept (no missing-core warn)";; esac
# A live fork inside the intent template's own Decisions section must still
# hard-fail — the plural "decisions" heading is in the fork matchers' scope.
"$LINT" 132 >/dev/null 2>&1; assert_exit $? 1 "imperative-mood fork in Decisions -> hard fail"
fork_dec_out=$("$LINT" 132 2>&1 || true)
case "$fork_dec_out" in *"imperative-mood fork"*) ok "imperative-mood fork fires in a Decisions section";; *) bad "fork in Decisions not caught: [$fork_dec_out]";; esac
# Lightweight-plan signals (PLANNING-PROTOCOL.md § "Plans are lightweight"):
# a plan past the line budget, and pickup choreography (a scripted park over
# surface movement) in a design section. Both warn; neither changes the exit.
"$LINT" 133 >/dev/null 2>&1; assert_exit $? 0 "plan past the line budget -> exit 0 (warn only)"
long_out=$("$LINT" 133 2>&1 || true)
case "$long_out" in *"lines (budget"*) ok "line-budget warn fires";; *) bad "line-budget warn missing: [$long_out]";; esac
short_out=$("$LINT" 100 2>&1 || true)
case "$short_out" in *"lines (budget"*) bad "line-budget warn fired on a one-page plan: [$short_out]";; *) ok "line-budget warn absent on a one-page plan";; esac
"$LINT" 134 >/dev/null 2>&1; assert_exit $? 0 "pickup choreography in Gotchas -> exit 0 (warn only)"
park_out=$("$LINT" 134 2>&1 || true)
case "$park_out" in *"pickup choreography in 'Gotchas'"*) ok "pickup-choreography warn fires in Gotchas";; *) bad "pickup-choreography warn missing: [$park_out]";; esac
# Control: the same words in a phase-0 bail path (its own heading) must not fire.
"$LINT" 135 >/dev/null 2>&1; assert_exit $? 0 "phase-0 bail path -> exit 0"
phase0_out=$("$LINT" 135 2>&1 || true)
case "$phase0_out" in *"pickup choreography"*) bad "pickup-choreography warn fired on a phase-0 bail path: [$phase0_out]";; *) ok "phase-0 bail path does not fire the pickup-choreography warn";; esac

# Static acceptance-command warnings remain advisory (exit 0), with a
# firing and quiet twin for each detector.
"$LINT" 136 >/dev/null 2>&1; assert_exit $? 0 "missing tracked command sources -> exit 0 (warn only)"
missing_commands_out=$("$LINT" 136 2>&1 || true)
case "$missing_commands_out" in
    *"no tracked source: fleet-does-not-exist"*)
        case "$missing_commands_out" in *"no tracked source: scripts/does_not_exist.py"*) ok "missing fleet and scripts command warnings fire";; *) bad "missing scripts command warning absent: [$missing_commands_out]";; esac;;
    *) bad "missing fleet command warning absent: [$missing_commands_out]";;
esac
tracked_commands_out=$("$LINT" 137 2>&1 || true)
case "$tracked_commands_out" in *"no tracked source"*) bad "tracked command source false-fired: [$tracked_commands_out]";; *) ok "tracked fleet and scripts commands stay quiet";; esac

"$LINT" 138 >/dev/null 2>&1; assert_exit $? 0 "flat ratchet promised green -> exit 0 (warn only)"
flat_ratchet_out=$("$LINT" 138 2>&1 || true)
case "$flat_ratchet_out" in *"ratchet promised green without --against"*) ok "flat ratchet warning fires";; *) bad "flat ratchet warning absent: [$flat_ratchet_out]";; esac
against_ratchet_out=$("$LINT" 139 2>&1 || true)
case "$against_ratchet_out" in *"ratchet promised green"*) bad "against ratchet false-fired: [$against_ratchet_out]";; *) ok "ratchet with --against stays quiet";; esac

"$LINT" 140 >/dev/null 2>&1; assert_exit $? 0 "misplaced record-control -> exit 0 (warn only)"
misplaced_control_out=$("$LINT" 140 2>&1 || true)
case "$misplaced_control_out" in *"--record-control lacks an explicit master-after-merge route"*) ok "record-control route warning fires";; *) bad "record-control route warning absent: [$misplaced_control_out]";; esac
routed_control_out=$("$LINT" 141 2>&1 || true)
case "$routed_control_out" in *"master-after-merge route"*) bad "routed record-control false-fired: [$routed_control_out]";; *) ok "master-after-merge record-control stays quiet";; esac

"$LINT" 142 >/dev/null 2>&1; assert_exit $? 0 "path-excluded green workflow -> exit 0 (warn only)"
excluded_workflow_out=$("$LINT" 142 2>&1 || true)
case "$excluded_workflow_out" in *"pull-request paths match no Affected files"*"perf-gate.yml"*) ok "workflow path-filter warning fires";; *) bad "workflow path-filter warning absent: [$excluded_workflow_out]";; esac
matched_workflow_out=$("$LINT" 143 2>&1 || true)
case "$matched_workflow_out" in *"pull-request paths match no Affected files"*) bad "matched workflow false-fired: [$matched_workflow_out]";; *) ok "workflow with a matching Affected file stays quiet";; esac

# Commands inside examples or explicitly rejected alternatives are evidence
# exclusions, not runnable criteria.
for excluded_issue in 144 145; do
    excluded_out=$("$LINT" "$excluded_issue" 2>&1 || true)
    case "$excluded_out" in
        *"no tracked source"*|*"ratchet promised green"*|*"master-after-merge route"*|*"pull-request paths match no Affected files"*)
            bad "excluded command shape warned for issue $excluded_issue: [$excluded_out]";;
        *) ok "excluded command shapes stay quiet for issue $excluded_issue";;
    esac
done
evidence_scope_out=$("$LINT" 146 2>&1 || true)
case "$evidence_scope_out" in *"no tracked source"*) bad "plan title or workflow filename treated as a command: [$evidence_scope_out]";; *) ok "command checks stay scoped to acceptance evidence, not titles or workflow filenames";; esac

# Gated self-config named in Affected files warns (one line per path, naming
# the owner route and the partly-gated pointer) and never changes the exit code.
"$LINT" 147 >/dev/null 2>&1; assert_exit $? 0 "gated Affected files -> exit 0 (warn only)"
gated_out=$("$LINT" 147 2>&1 || true)
for gated_path in .claude/commands/role-worker.md .claude/agents/foo.md .claude/skills/foo/SKILL.md; do
    case "$gated_out" in
        *"gated self-config $gated_path: no dispatched role may edit it"*) ok "gated-path warning names $gated_path";;
        *) bad "gated-path warning absent for $gated_path: [$gated_out]";;
    esac
done
case "$gated_out" in
    *"owner or a session the owner is driving"*"Owner action"*"fleet:gated"*"FLEET-FEEDBACK-HANDLING.md"*) ok "gated-path warning carries the owner route and the partly-gated pointer";;
    *) bad "gated-path warning lacks the owner route or pointer: [$gated_out]";;
esac
case "$gated_out" in *"gated self-config foo.cpp"*) bad "non-gated foo.cpp flagged: [$gated_out]";; *) ok "gated-path warning skips the non-gated sibling";; esac
unnormalized_out=$("$LINT" 150 2>&1 || true)
unnormalized_count=$(printf '%s\n' "$unnormalized_out" | grep -c "gated self-config .claude/commands/role-worker.md:" || true)
if [ "$unnormalized_count" = 1 ]; then ok "two spellings of one gated path warn once, under its normalized name"; else bad "expected one role-worker.md warning, got $unnormalized_count: [$unnormalized_out]"; fi
case "$unnormalized_out" in *"gated self-config .claude/agents/foo.md:"*) ok "gated path behind .. and // still warns";; *) bad "unnormalized .claude/agents path evaded the warning: [$unnormalized_out]";; esac
case "$unnormalized_out" in *"comments.md"*) bad "path that resolves outside the gate was flagged: [$unnormalized_out]";; *) ok "path that resolves outside the gate stays quiet";; esac
backslash_out=$("$LINT" 151 2>&1 || true)
case "$backslash_out" in *"gated self-config .claude/commands/role-worker.md:"*) ok "backslash spelling of a gated path warns under its slash name";; *) bad "backslash spelling evaded the warning: [$backslash_out]";; esac

# Native Windows on any host: the lint's python starts with os.path.normpath
# replaced by ntpath's, which returns backslashes.
WINPATH_SHIM="$TMPROOT/winpath-shim"
mkdir -p "$WINPATH_SHIM"
cat > "$WINPATH_SHIM/sitecustomize.py" <<'PYEOF'
import ntpath
import os
import types

windows_path = types.ModuleType("os.path")
windows_path.__dict__.update(os.path.__dict__)
windows_path.normpath = ntpath.normpath
os.path = windows_path
PYEOF
winpath_probe=$(PYTHONPATH="$WINPATH_SHIM" python3 -c 'import os; print(os.path.normpath("a/b"))' | tr -d '\r')
if [ "$winpath_probe" = 'a\b' ]; then ok "Windows normpath shim is active"; else bad "Windows normpath shim inactive: [$winpath_probe]"; fi
winpath_out=$(PYTHONPATH="$WINPATH_SHIM" "$LINT" 147 2>&1 || true)
for gated_path in .claude/commands/role-worker.md .claude/agents/foo.md .claude/skills/foo/SKILL.md; do
    case "$winpath_out" in
        *"gated self-config $gated_path:"*) ok "Windows normpath: warning names $gated_path";;
        *) bad "Windows normpath: warning absent for $gated_path: [$winpath_out]";;
    esac
done
non_gated_out=$("$LINT" 148 2>&1 || true)
case "$non_gated_out" in *"gated self-config"*) bad "non-gated .claude/rules path false-fired: [$non_gated_out]";; *) ok "non-gated .claude/rules/comments.md stays quiet";; esac
prose_out=$("$LINT" 149 2>&1 || true)
case "$prose_out" in *"gated self-config"*) bad "gated path in prose outside Affected files fired: [$prose_out]";; *) ok "gated path outside Affected files stays quiet";; esac

# The scout and the lint read one definition: neither carries a gate-pattern
# literal, both import the shared module, and the shared module owns the set.
SHARED="$SCRIPT_DIR/fleet_gated_self_config.py"
SCOUT="$SCRIPT_DIR/fleet-state-scout"
for consumer in "$LINT" "$SCOUT"; do
    name=$(basename "$consumer")
    if grep -q "from fleet_gated_self_config import" "$consumer"; then ok "$name imports the shared gated-self-config predicate"; else bad "$name does not import fleet_gated_self_config"; fi
    if grep -v -E '^[[:space:]]*#' "$consumer" | grep -q -E 'role-\*\.md|\.claude/agents/|/SKILL\.md'; then bad "$name carries its own gate-pattern literal"; else ok "$name carries no gate-pattern literal"; fi
done
if grep -q -E 'role-\*\.md' "$SHARED" && grep -q '\.claude/agents/' "$SHARED" && grep -q '/SKILL\.md' "$SHARED"; then ok "shared module owns all three gate shapes"; else bad "shared module is missing a gate shape"; fi
DRAFT="$TMPROOT/plan.md"
native_path() {
    python3 -c 'from pathlib import Path; import sys; print(Path(sys.argv[1]).resolve())' "$1" | tr -d '\r'
}
GH_PLAN_FIXTURE=$(native_path "$DRAFT")
GH_CALL_LOG=$(native_path "$TMPROOT/calls")
export GH_PLAN_FIXTURE GH_CALL_LOG

fault_model_row() {
    local entry="$1" required="$2" repo="${3:-engine}" model expected label output actual mode
    local heading="${4:-### Affected files}"
    for model in missing blank example fenced-heading actors exemption qualified; do
        expected=$required
        {
            printf '%s\n' "${GOOD_PLAN%%### Affected files*}" "$heading" "$entry"
            case "$model" in
                missing) ;;
                blank) printf '### Fault model\n  \t\n' ;;
                example) printf '### Fault model\n~~~\nexample only\n~~~\n' ;;
                fenced-heading) printf '```md\n### Fault model\nexample\n```\n' ;;
                actors) printf '### Fault model\n#### Actors\nTwo claimants, one winner.\n'; expected=0 ;;
                exemption) printf '### Fault model (exempt)\nOnly help text changes.\n'; expected=0 ;;
                qualified) printf '### Fault model — exemption\nOnly help text changes.\n'; expected=0 ;;
            esac
            printf '%s\n' "${GOOD_PLAN#*- foo.cpp}"
        } > "$DRAFT"
        for mode in draft issue; do
            if [[ $mode == draft ]]; then
                output=$("$LINT" --repo "$repo" --body-file "$DRAFT" 2>&1)
            else
                output=$("$LINT" --repo "$repo" 8800 2>&1)
            fi
            actual=$?
            label="fault model $mode $repo $heading ${entry//$'\n'/ } $model"
            if [[ $actual == "$expected" && ( $expected == 0 || $output == *'Fault model'* ) ]]; then
                ok "$label"
            else
                bad "$label expected $expected, got $actual [$output]"
            fi
            count=$((count + 1))
        done
    done
}

fault_model_matrix() {
    local count=0
    fault_model_row '- scripts/fleet/fleet-claim' 1
    fault_model_row '- scripts/fleet/fleet-claim' 1 engine '### Affected files (best-known set)'
    fault_model_row '- scripts/fleet/fleet-claim' 1 engine '## Affected files / new'
    fault_model_row $'- Update the claim tool\n  `scripts/fleet/fleet-claim`' 1
    fault_model_row $'- Update the lease tool\n  engine/tools/bin/ir-acquire' 1
    fault_model_row '- engine/tools/bin/ir-acquire: edit' 1
    fault_model_row '- engine/tools/lib/quiet_window.py, edit' 1
    fault_model_row '- scripts/fleet/README.md: edit' 0
    fault_model_row '* `scripts/fleet/new-helper`' 1
    fault_model_row '+ .\scripts\fleet\tests\..\fleet-claim' 1
    fault_model_row $'#### Scripts\n- scripts/fleet/' 1
    fault_model_row '- scripts/fleet/fleet-*' 1
    fault_model_row '- engine/tools/bin/ir-acquire — `lease`' 1
    fault_model_row '- `engine/tools/lib/concurrency_helpers.sh`' 1
    fault_model_row '- engine/tools/lib/quiet_window.py' 1
    fault_model_row '- scripts/fleet/tests/test.sh' 0
    fault_model_row '- scripts/fleet/README.md' 0
    fault_model_row '- scripts/fleetish/tool' 0
    fault_model_row $'~~~\n- scripts/fleet/ignored\n~~~' 0
    fault_model_row $'- foo.cpp\n### Notes\n- `scripts/fleet/tool`' 0
    fault_model_row '- scripts/fleet/fleet-claim' 0 game
    echo "fault_model_matrix: $count cases"
}
fault_model_matrix

write_acceptance() {
    printf '%s\n' "$GOOD_PLAN" | awk '1; /^### Acceptance criteria$/ { exit }' > "$DRAFT"
    cat >> "$DRAFT"
    printf '\n### Gotchas\nnone\n' >> "$DRAFT"
}

check_draft_parity() {
    local expected="$1" description="$2" posted draft
    posted=$("$LINT" 8800 2>&1)
    assert_exit $? "$expected" "$description posted plan status"
    : > "$TMPROOT/calls"
    draft=$("$LINT" --body-file "$DRAFT" 2>&1)
    assert_exit $? "$expected" "$description draft plan status"
    if [[ "${posted//#8800/draft}" == "$draft" ]]; then
        ok "$description draft and posted findings match"
    else
        bad "$description draft and posted findings differ"
        printf '  posted: %s\n  draft: %s\n' "$posted" "$draft"
    fi
    if [[ ! -s "$TMPROOT/calls" ]]; then ok "$description draft calls no GitHub"; else bad "$description draft calls no GitHub"; fi
}

write_acceptance <<'EOF'
- `fleet-rules-sweep --pattern 'word \(one two\)$' scripts/fleet/fleet-plan-lint` compiles.
- `python3 scripts/gui-verify.py IRLauncher -- --gui-extra` accepts a target before forwarding; --target would be rejected.
- `python3 scripts/render-verify.py --target IRShapeDebug --no-build` passes.
- `python3 scripts/light-verify.py --if-changed` passes.
- `python3 scripts/pipeline-verify.py --config both --no-build` passes.
- `fleet-jobs start gui-verify --name sample -- IRLauncher --no-build -- --gui-extra` passes.
- Rejected alternative: `fleet-rules-sweep --pattern '(' scripts/fleet/fleet-plan-lint` and `python3 scripts/gui-verify.py --target IRLauncher`.
- Examples:
  ```bash
  fleet-rules-sweep --pattern '(' scripts/fleet/fleet-plan-lint
  python3 scripts/light-verify.py --unknown-light
  ```
- `python3 scripts/gui-verify.py <target>` requires a concrete target.
- `fleet-rules-sweep --pattern "$PATTERN" scripts/fleet/fleet-plan-lint` depends on the shell.
EOF
check_draft_parity 0 "valid, illustrative and dynamic commands"

write_acceptance <<'EOF'
- python3 scripts/light-verify.py --if-changed passes.
- Run the check and confirm
  python3 scripts/light-verify.py --if-changed passes.
EOF
check_draft_parity 0 "bare commands with trailing prose"

write_acceptance <<'EOF'
- `render-verify.py --target IRShapeDebug [--no-build]` passes.
- `light-verify.py ...` passes.
- `render-verify.py --target IRShapeDebug …` passes.
- `fleet-jobs start gui-verify -- IRLauncher [--timeout 30]` passes.
EOF
check_draft_parity 0 "verifier placeholders"

write_acceptance <<'EOF'
- `fleet-rules-sweep --pattern '(' scripts/fleet/fleet-plan-lint` fails.
- `python3 scripts/gui-verify.py --target IRLauncher` fails.
- `python3 scripts/render-verify.py --unknown-render` fails.
- `python3 scripts/light-verify.py --unknown-light` fails.
- `python3 scripts/pipeline-verify.py --unknown-pipeline` fails.
- `fleet-jobs start light-verify -- --unknown-job` fails.
EOF
check_draft_parity 1 "invalid commands"
invalid_out=$("$LINT" 8800 2>&1)
for expected in "fleet-rules-sweep: invalid --pattern '('" \
    "gui-verify: unrecognized arguments: --target" \
    "render-verify: unrecognized arguments: --unknown-render" \
    "light-verify: unrecognized arguments: --unknown-light" \
    "pipeline-verify: unrecognized arguments: --unknown-pipeline" \
    "light-verify: unrecognized arguments: --unknown-job"; do
    case "$invalid_out" in
        *"$expected"*) ok "$expected";;
        *) bad "$expected";;
    esac
done

"$LINT" --body-file "$DRAFT" 8800 >/dev/null 2>&1
assert_exit $? 2 "conflicting plan sources are a usage error"
"$LINT" --body-file "$TMPROOT/missing.md" >/dev/null 2>&1
assert_exit $? 2 "unreadable draft is an input error"

GAME_FIXTURE="$TMPROOT/alternate"
git init -q "$GAME_FIXTURE"
mkdir -p "$GAME_FIXTURE/scripts"
touch "$GAME_FIXTURE/scripts/fixture-tracked.sh" "$GAME_FIXTURE/scripts/fixture-untracked.sh"
git -C "$GAME_FIXTURE" add scripts/fixture-tracked.sh
GAME_NATIVE=$(native_path "$GAME_FIXTURE")
write_acceptance <<'EOF'
- `bash scripts/fixture-tracked.sh` passes.
- `bash scripts/fixture-untracked.sh` is a work in progress.
- `fleet-plan-lint` checks the plan.
EOF
repo_out=$(FLEET_GAME_ROOT="$GAME_NATIVE" "$LINT" --repo game 8800 2>&1)
assert_exit $? 0 "alternate checkout lint status"
case "$repo_out" in
    *"no tracked source: scripts/fixture-tracked.sh"*) bad "alternate repo recognizes its tracked script";;
    *) ok "alternate repo recognizes its tracked script";;
esac
case "$repo_out" in
    *"no tracked source: scripts/fixture-untracked.sh"*) ok "alternate repo warns for an untracked script";;
    *) bad "alternate repo warns for an untracked script";;
esac
case "$repo_out" in
    *"no tracked source: fleet-plan-lint"*) bad "alternate repo resolves shared Fleet command";;
    *) ok "alternate repo resolves shared Fleet command";;
esac
missing_repo=$(FLEET_GAME_ROOT="$GAME_NATIVE/missing" "$LINT" --repo game 8800 2>&1)
case "$missing_repo" in
    *"repository-local checks unavailable: no game checkout"*) ok "missing alternate checkout is explicit";;
    *) bad "missing alternate checkout is explicit";;
esac

(
    set -e
    ENGINE_FIXTURE="$TMPROOT/engine"
    git init -q "$ENGINE_FIXTURE"
    for fixture in "$ENGINE_FIXTURE" "$GAME_FIXTURE"; do
        git -C "$fixture" -c user.name=Fixture -c user.email=fixture@example.invalid \
            commit -q --allow-empty -m fixture
        git -C "$fixture" worktree add -q --detach .claude/worktrees/pool-test HEAD
    done
    GAME_TWIN="$GAME_FIXTURE/.claude/worktrees/pool-test"
    touch "$GAME_TWIN/scripts/fixture-twin.sh"
    git -C "$GAME_TWIN" add scripts/fixture-twin.sh
    write_acceptance <<'EOF'
- `bash scripts/fixture-twin.sh` passes.
EOF
    cd "$ENGINE_FIXTURE/.claude/worktrees/pool-test"
    FLEET_ENGINE_ROOT="$(native_path .)" FLEET_GAME_ROOT="$GAME_NATIVE" "$LINT" --repo game 8800
) > "$TMPROOT/twin-result" 2>&1
twin_status=$?
if [[ "$twin_status" == 0 ]] && ! grep -q 'no tracked source: scripts/fixture-twin.sh' "$TMPROOT/twin-result"; then
    ok "pool lint uses the paired checkout index"
else
    bad "pool lint uses the paired checkout index"
    cat "$TMPROOT/twin-result"
fi

set -e

echo "================================"
echo "  PASS: $PASS    FAIL: $FAIL"
echo "================================"
[[ "$FAIL" -eq 0 ]]
