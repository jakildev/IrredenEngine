#!/usr/bin/env bash
# Test the fleet-queue-ingest planning gate.
#
# An approved issue with no `## Plan` issue comment must be bounced to
# fleet:needs-plan (never stamped fleet:queued), with an explanatory comment.
# Escape hatches: a `## Plan` comment, an explicit "investigation spike" in the
# title/body, the `[no-plan]` tag, the `human:no-plan` label, the `fleet:plan-review` early-skip, and a
# non-404 probe failure (fail open — a transient API error must never bounce a
# planned issue).
#
# HOME is redirected to a temp dir so the script's hardcoded projection/log/lock
# paths land in the sandbox, and `gh` is stubbed to canned issue/PR surfaces.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
INGEST="$SCRIPT_DIR/fleet-queue-ingest"

if [[ ! -x "$INGEST" ]]; then
    echo "test setup: fleet-queue-ingest not found at $INGEST" >&2
    exit 1
fi

PASS=0
FAIL=0
TMPROOT=""
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
ok()  { PASS=$((PASS + 1)); echo "  ok: $1"; }
bad() { FAIL=$((FAIL + 1)); echo "  FAIL: $1"; }

TMPROOT=$(mktemp -d)
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"
export HOME="$TMPROOT/home"
mkdir -p "$HOME/.fleet/state/projections" "$HOME/.fleet/logs"


PROJ="$HOME/.fleet/state/projections/queue-manager-ingest.json"
# issue 740 = no plan anywhere, not a spike            → bounce to fleet:needs-plan
# issue 743 = no plan, body declares investigation spike → stamp
# issue 745 = `## Plan` issue comment, no file           → stamp (the canonical path)
# issue 746 = `[no-plan]` opt-out tag in title            → stamp
# issue 747 = human:no-plan opt-out label                 → stamp
# issue 748 = fleet:plan-review (plan not yet vetted)    → early-skip (no stamp/bounce)
# issue 749 = fleet:agent-approved + fleet:no-plan (follow-up lane) → stamp
# issue 750 = fleet:agent-approved, no plan, no opt-out  → bounce to fleet:needs-plan
# issue 751 = fleet:agent-approved + filed plan + fleet:plan-review → early-skip
# issue 752 = a graduated verification-run triage stamp (approval, model label,
#             fleet:no-plan; model only on the label)    → stamp
cat > "$PROJ" <<'JSON'
{"pending_issues":[
  {"number":740,"repo":"engine"},
  {"number":743,"repo":"engine"},
  {"number":745,"repo":"engine"},
  {"number":746,"repo":"engine"},
  {"number":747,"repo":"engine"},
  {"number":748,"repo":"engine"},
  {"number":749,"repo":"engine"},
  {"number":750,"repo":"engine"},
  {"number":751,"repo":"engine"},
  {"number":752,"repo":"engine"},
  {"number":753,"repo":"engine"}
],"unblock_issues":[]}
JSON

# --- gh stub --------------------------------------------------------------
STUB_DIR="$TMPROOT/bin"
mkdir -p "$STUB_DIR"
export EDIT_LOG="$TMPROOT/edit.log"; : > "$EDIT_LOG"
export COMMENT_LOG="$TMPROOT/comment.log"; : > "$COMMENT_LOG"
cat > "$STUB_DIR/gh" <<'GHSTUB'
#!/usr/bin/env python3
import json, os, sys
args = sys.argv[1:]
if args[0] == "api" and "/comments?per_page=100" in args[1]:
    if os.environ.get("FAIL_LOOKUP"):
        sys.exit(1)
    path = os.environ["COMMENT_LOG"] + args[1].split("/")[4]
    print(open(path).read() if os.path.exists(path) else "[]")
    sys.exit(0)
if args[:2] == ["issue", "view"]:
    n = args[2] if len(args) > 2 else ""
    bodies = {
        "740": '{"title":"render: fix residual","body":"**Model:** opus\\n**Blocked by:** (none)","labels":[{"name":"human:approved"}]}',
        "743": '{"title":"render: probe the culling path","body":"**Model:** opus\\n**Blocked by:** (none)\\n\\nExplicit investigation spike: report findings, no fix expected.","labels":[{"name":"human:approved"}]}',
        "745": '{"title":"render: planned via comment","body":"**Model:** opus\\n**Blocked by:** (none)","labels":[{"name":"human:approved"}],"comments":[{"authorAssociation":"OWNER","body":"## Plan: do the thing\\n\\nstep one"}]}',
        "746": '{"title":"render: tiny tweak [no-plan]","body":"**Model:** sonnet\\n**Blocked by:** (none)","labels":[{"name":"human:approved"}]}',
        "747": '{"title":"render: human said skip","body":"**Model:** opus\\n**Blocked by:** (none)","labels":[{"name":"human:approved"},{"name":"human:no-plan"}]}',
        "748": '{"title":"render: plan under review","body":"**Model:** opus\\n**Blocked by:** (none)","labels":[{"name":"human:approved"},{"name":"fleet:plan-review"}]}',
        "749": '{"title":"render: stale baseline follow-up","body":"**Model:** sonnet\\n**Blocked by:** (none)","labels":[{"name":"fleet:agent-approved"},{"name":"fleet:no-plan"}]}',
        "750": '{"title":"render: verified defect, fix unknown","body":"**Model:** opus\\n**Blocked by:** (none)","labels":[{"name":"fleet:agent-approved"}]}',
        "751": '{"title":"render: follow-up filed with plan","body":"**Model:** sonnet\\n**Blocked by:** (none)","labels":[{"name":"fleet:agent-approved"},{"name":"fleet:plan-review"}],"comments":[{"authorAssociation":"OWNER","body":"## Plan: filed by the finder\\n\\nstep one"}]}',
        "752": '{"title":"perf: measure the grid on windows","body":"Run the parity measurement.","labels":[{"name":"fleet:agent-approved"},{"name":"fleet:sonnet"},{"name":"fleet:no-plan"}],"comments":[{"authorAssociation":"OWNER","body":"## Triage\\n\\n**Verdict:** recommend-approve\\n**Class:** verification-run"}]}',
        "753": '{"title":"render: plan posted by an outside account","body":"**Model:** opus\\n**Blocked by:** (none)","labels":[{"name":"human:approved"}],"comments":[{"authorAssociation":"NONE","body":"## Plan: do the thing\\n\\nstep one"}]}',
    }
    print(bodies.get(n, '{"title":"","body":"","labels":[]}'))
elif args[:2] == ["issue", "edit"]:
    if os.environ.get("INTERRUPT") and args[2] in ("740", "754") and "fleet:queued" not in args:
        sys.exit(1)
    with open(os.environ["EDIT_LOG"], "a") as f:
        f.write(" ".join(args) + "\n")
elif args[:2] == ["issue", "comment"]:
    with open(os.environ["COMMENT_LOG"] + args[2], "w") as f:
        json.dump([{"body": args[args.index("--body")+1], "user": {"login": "jakildev"},
                    "html_url": "https://example.invalid/comment"}], f)
    with open(os.environ["COMMENT_LOG"], "a") as f:
        f.write(" ".join(args) + "\n")
elif args[:2] == ["pr", "list"]:
    print(json.dumps([{"title": "fix", "number": 999, "body": "Closes #754"}]
                     if "#754" in args else []))
sys.exit(0)
GHSTUB
chmod +x "$STUB_DIR/gh"
# Native-Windows twin: fleet-queue-ingest invokes `gh` from PYTHON
# (subprocess), which cannot exec an extensionless shebang script on
# native-Windows python3 (mingw64) — see scripts/fleet/CLAUDE.md's
# native-Windows PATHEXT rule. Inert on POSIX hosts.
cat > "$STUB_DIR/gh.bat" <<'BATEOF'
@echo off
python3 "%~dp0gh" %*
BATEOF
export PATH="$STUB_DIR:$PATH"

# Per-issue edit-log line (gh issue edit <N> ...) for assertions. Tolerates
# no-match (empty) without tripping `set -e` / pipefail.
edit_line() { grep -E "(^| )edit ${1}( |$)" "$EDIT_LOG" | head -1 || true; }

cp "$PROJ" "$PROJ.orig"
seen="$HOME/.fleet/state/seen-hashes/queue-manager-ingest"
mkdir -p "$(dirname "$seen")"
printf '%s\n' '{"pending_issues":[{"number":740,"repo":"engine"}]}' > "$PROJ"
: > "$seen"
FAIL_LOOKUP=1 bash "$INGEST" >/dev/null 2>&1
if [[ ! -f "$seen" && ! -s "$COMMENT_LOG" && ! -s "$EDIT_LOG" ]] &&
    grep -q '740: planning gate comment failed' "$HOME/.fleet/logs/queue-ingest.log"; then
    ok "failed planning lookup logged and retry armed without writes"
else
    bad "failed planning lookup lost the retry, warning or write guard"
fi

for pair in 740:fleet:needs-plan 754:fleet:scope-shipped; do
    n="${pair%%:*}"
    : > "$EDIT_LOG"
    : > "$seen"
    printf '{"pending_issues":[{"number":%s,"repo":"engine"},{"number":746,"repo":"engine"}]}' "$n" > "$PROJ"
    if INTERRUPT=1 bash "$INGEST" >/dev/null 2>&1 && [[ "$(edit_line 746)" == *fleet:queued* && -z "$(edit_line "$n")" ]]; then
        ok "failed label for $n leaves unrelated work eligible"
    else
        bad "failed label for $n disrupted stamping"
    fi
    if [[ -f "$seen" ]]; then
        bad "failed label for $n consumed the retry"
    fi
    bash "$INGEST" >/dev/null 2>&1
    if [[ $(grep -c "issue comment $n " "$COMMENT_LOG") == 1 && "$(edit_line "$n")" == *"${pair#*:}"* ]]; then
        ok "one post and recovered label for $n"
    else
        bad "retry did not recover $n"
    fi
done
cp "$PROJ.orig" "$PROJ"
: > "$EDIT_LOG"
echo "=== run fleet-queue-ingest over planned/unplanned approved issues ==="
bash "$INGEST" >/dev/null 2>&1 || true

# --- Bounce path -----------------------------------------------------------
# issue 740 (no plan, not a spike) → fleet:needs-plan added, fleet:queued withheld.
l740=$(edit_line 740)
if [[ -n "$l740" && "$l740" == *"fleet:needs-plan"* && "$l740" != *"fleet:queued"* ]]; then
    ok "unplanned #740 bounced to fleet:needs-plan without fleet:queued"
else
    bad "unplanned #740 mis-handled: '$l740'"
fi
# The bounce must not stamp a model label either — labeling is planning output.
if [[ "$l740" != *"fleet:opus"* && "$l740" != *"fleet:sonnet"* && "$l740" != *"fleet:fable"* ]]; then
    ok "#740 bounce carried no model label"
else
    bad "#740 bounce wrongly stamped a model label: '$l740'"
fi
if grep -qE '(^| )comment 740( |$)' "$COMMENT_LOG"; then
    ok "#740 got an explanatory planning-gate comment"
else
    bad "#740 bounced silently — no comment posted"
fi

# --- Escape hatches --------------------------------------------------------
# issue 743 (explicit investigation spike, no plan) → stamped.
l743=$(edit_line 743)
if [[ -n "$l743" && "$l743" == *"fleet:queued"* && "$l743" != *"fleet:needs-plan"* ]]; then
    ok "#743 (explicit investigation spike) stamped without a plan"
else
    bad "#743 spike escape hatch failed: '$l743'"
fi


# --- Comment-based plan + opt-outs -------------------------------------------
# issue 745 (`## Plan` issue comment) → stamped (the canonical path).
l745=$(edit_line 745)
if [[ -n "$l745" && "$l745" == *"fleet:queued"* && "$l745" != *"fleet:needs-plan"* ]]; then
    ok "#745 (## Plan comment) stamped fleet:queued"
else
    bad "#745 comment-based plan mis-handled: '$l745'"
fi

# issue 753: the only `## Plan` comment is an outside account's → bounced, as
# if it had none. Issue 745 is the same thread with the plan left unannotated.
l753=$(edit_line 753)
if [[ -n "$l753" && "$l753" == *"fleet:needs-plan"* && "$l753" != *"fleet:queued"* ]]; then
    ok "#753 (## Plan from an outside account) bounced to fleet:needs-plan"
else
    bad "#753 queued on a plan an outside account wrote: '$l753'"
fi

# issue 746 ([no-plan] tag in title) → stamped (opt-out).
l746=$(edit_line 746)
if [[ -n "$l746" && "$l746" == *"fleet:queued"* && "$l746" != *"fleet:needs-plan"* ]]; then
    ok "#746 ([no-plan] opt-out tag) stamped without a plan"
else
    bad "#746 [no-plan] opt-out failed: '$l746'"
fi

# issue 747 (human:no-plan label) → stamped (opt-out).
l747=$(edit_line 747)
if [[ -n "$l747" && "$l747" == *"fleet:queued"* && "$l747" != *"fleet:needs-plan"* ]]; then
    ok "#747 (human:no-plan opt-out label) stamped without a plan"
else
    bad "#747 human:no-plan opt-out failed: '$l747'"
fi

# issue 748 (fleet:plan-review) → early-skipped: neither queued nor bounced.
l748=$(edit_line 748)
if [[ -z "$l748" ]]; then
    ok "#748 (fleet:plan-review) early-skipped — no stamp, no bounce"
else
    bad "#748 plan-review issue was not skipped: '$l748'"
fi

# --- Agent-approved follow-up lane -------------------------------------------
# issue 749 (fleet:agent-approved + fleet:no-plan, no human:approved) → stamped.
l749=$(edit_line 749)
if [[ -n "$l749" && "$l749" == *"fleet:queued"* && "$l749" != *"fleet:needs-plan"* ]]; then
    ok "#749 (agent-approved + fleet:no-plan) stamped without a plan"
else
    bad "#749 fleet:no-plan opt-out failed: '$l749'"
fi

# issue 750 (fleet:agent-approved, no plan, no opt-out) → planning gate applies
# identically to the agent lane: bounced to fleet:needs-plan, never queued.
l750=$(edit_line 750)
if [[ -n "$l750" && "$l750" == *"fleet:needs-plan"* && "$l750" != *"fleet:queued"* ]]; then
    ok "#750 (planless agent-approved) bounced to fleet:needs-plan"
else
    bad "#750 planless agent-approved mis-handled: '$l750'"
fi

# issue 751 (agent-approved, filer-authored plan awaiting vetting) → early-skip,
# same as the planner-swapped issue 748 — ingest waits for the plan reviewer.
l751=$(edit_line 751)
if [[ -z "$l751" ]]; then
    ok "#751 (agent-approved + filed plan + plan-review) early-skipped"
else
    bad "#751 filed-plan follow-up was not skipped: '$l751'"
fi

# issue 752: the label set fleet-triage-sweep stamps on a verification-run
# needs no plan and no body model field to queue.
l752=$(edit_line 752)
if [[ -n "$l752" && "$l752" == *"fleet:queued"* && "$l752" != *"fleet:needs-plan"* ]]; then
    ok "#752 (graduated verification-run stamp) queued without a plan"
else
    bad "#752 verification-run stamp did not queue: '$l752'"
fi

echo
echo "================================"
echo "  PASS: $PASS    FAIL: $FAIL"
echo "================================"
[[ "$FAIL" -eq 0 ]]
