#!/usr/bin/env bash
# Stateful close/reopen and recovery coverage for fleet-rebase.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/lib_preflight.sh"
source "$SCRIPT_DIR/lib_assert.sh"

ROOT="$(cd "$SCRIPT_DIR/../../.." && pwd)"
SUBJECT="$ROOT/scripts/fleet/fleet-rebase"
TMPROOT=$(mktemp -d "${TMPDIR:-/tmp}/fleet-rebase-stranded.XXXXXX")
trap 'rm -rf "$TMPROOT"' EXIT

export FLEET_ENGINE_ROOT="$TMPROOT/engine"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_REBASE_SCRATCH="$TMPROOT/scratch"
export FLEET_LIB_DIR="$ROOT/scripts/fleet"
export FLEET_REBASE_NOW=1798762200
export STUB_STATE="$TMPROOT/stub-state.json"
mkdir -p "$FLEET_ENGINE_ROOT/.git" "$FLEET_STATE_DIR/projections" "$TMPROOT/bin"
printf '{"prs":[]}' > "$FLEET_STATE_DIR/projections/merger.json"

cat > "$TMPROOT/bin/gh" <<'PY'
#!/usr/bin/env python3
import base64
import json
import os
import sys

path = os.environ["STUB_STATE"]
with open(path, encoding="utf-8") as f:
    state = json.load(f)


def save():
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(state, f)
    os.replace(tmp, path)


def workflow(path_name):
    text = "name: gate\non:\n  pull_request:\n"
    if state.get("unbuilt") and path_name.endswith("/c.yml"):
        text = ("name: Long\non:\n  pull_request:\n    branches: [master]\n"
                "    paths:\n      - 'engine/**'\njobs:\n  build:\n"
                "    if: github.event_name != 'pull_request' || "
                "github.event.pull_request.base.ref == 'master'\n")
    return {"encoding": "base64", "content": base64.b64encode(text.encode()).decode(), "path": path_name}


def pr_row():
    return {
        "number": 44,
        "createdAt": "2026-01-01T00:00:00Z",
        "headRefName": "feature",
        "headRefOid": state["head"],
        "baseRefName": state.get("base", "master"),
        "mergeable": state.get("mergeable", "MERGEABLE"),
        "labels": [{"name": item} for item in state.get("labels", [])],
        "statusCheckRollup": [{
            "__typename": "StatusContext", "state": "PENDING",
        }],
    }


args = sys.argv[1:]
if args[:1] == ["api"]:
    endpoint = args[1]
    bare = endpoint.split("?", 1)[0]
    if bare == "repos/jakildev/IrredenEngine/issues/44/comments":
        body = state.get("comments", [])
    elif bare == "repos/jakildev/IrredenEngine":
        body = {"default_branch": "master"}
    elif bare == "repos/jakildev/IrredenEngine/pulls":
        body = [pr_row()] if state["state"] == "OPEN" else []
    elif bare == "repos/jakildev/IrredenEngine/pulls/44":
        body = {"changed_files": state.get("changed_files", 1)}
    elif bare == "repos/jakildev/IrredenEngine/pulls/44/files":
        body = [{"filename": "engine/a.cpp"}]
    elif bare.endswith("/contents/.github/workflows"):
        body = [
            {"type": "file", "name": "a.yml", "path": ".github/workflows/a.yml"},
            {"type": "file", "name": "b.yml", "path": ".github/workflows/b.yml"},
            {"type": "file", "name": "c.yml", "path": ".github/workflows/c.yml"},
        ]
    elif "/contents/.github/workflows/" in bare:
        body = workflow(bare.split("/contents/", 1)[1])
    elif bare.endswith("/actions/runs"):
        if "status=queued" in endpoint:
            if "--jq" in args:
                print(0)
                raise SystemExit
            body = {"total_count": 0, "workflow_runs": []}
        else:
            runs = [{
                "id": 1, "path": ".github/workflows/a.yml@refs/heads/master",
                "status": "completed", "conclusion": "success",
                "created_at": "2026-01-01T00:00:00Z",
            }]
            if state.get("inflight"):
                runs.append({
                    "id": 2, "path": ".github/workflows/b.yml@refs/heads/master",
                    "status": "in_progress", "conclusion": None,
                    "created_at": "2026-01-01T00:02:00Z",
                })
            elif state.get("runs_started"):
                runs.append({
                    "id": 2, "path": ".github/workflows/b.yml@refs/heads/master",
                    "status": "completed", "conclusion": "success",
                    "created_at": "2026-01-01T00:03:00Z",
                })
                runs.append({
                    "id": 3, "path": ".github/workflows/c.yml@refs/heads/master",
                    "status": "completed", "conclusion": "success",
                    "created_at": "2026-01-01T00:03:00Z",
                })
            if state.get("unbuilt") and not state.get("runs_started"):
                # Every gate ran while the pull request was stacked; c.yml never
                # built: no run, or in a native stack a run with its job skipped.
                runs.append({**runs[0], "id": 4,
                             "path": ".github/workflows/b.yml@refs/heads/master"})
                if state.get("skipped"):
                    runs.append({**runs[0], "id": 5, "conclusion": "skipped",
                                 "path": ".github/workflows/c.yml@refs/heads/master"})
            for row in runs:
                row["event"] = "pull_request"
            body = {"total_count": len(runs), "workflow_runs": runs}
    elif bare.endswith("/issues/44/events"):
        body = state["events"]
    elif endpoint.endswith("/commits?sha=master&until=2026-01-01T00%3A00%3A00Z&per_page=1"):
        body = [{"sha": "e" * 40}]
    elif bare.endswith("/commits/master"):
        if "--jq" in args:
            print("f" * 40)
            raise SystemExit
        body = {"sha": "f" * 40}
    else:
        print(f"unhandled api: {endpoint}", file=sys.stderr)
        raise SystemExit(1)
    print(json.dumps(body))
    raise SystemExit

if args[:2] == ["pr", "list"]:
    print(json.dumps([pr_row()] if state["state"] == "OPEN" else []))
    raise SystemExit

if args[:2] == ["pr", "view"]:
    print(f"{state['state']}\t{state['head']}")
    raise SystemExit

if args[:2] == ["pr", "close"]:
    state["calls"].append("close")
    if state.get("close_fails"):
        save()
        raise SystemExit(1)
    state["state"] = "CLOSED"
    save()
    raise SystemExit

if args[:2] == ["pr", "reopen"]:
    state["calls"].append("reopen")
    if state.get("reopen_failures", 0) > 0:
        state["reopen_failures"] -= 1
        save()
        raise SystemExit(1)
    state["state"] = "OPEN"
    state["runs_started"] = True
    state["events"].append({
        "event": "reopened", "created_at": "2026-01-01T00:04:00Z",
    })
    save()
    raise SystemExit

if args[:2] == ["pr", "comment"]:
    state["comments"] = [{"user": {"login": "jakildev"}, "body": args[args.index("--body")+1],
                          "html_url": "https://example.invalid/comment"}]
    state["calls"].append("comment")
    save()
    raise SystemExit

print(f"unhandled gh: {' '.join(args)}", file=sys.stderr)
raise SystemExit(1)
PY
chmod +x "$TMPROOT/bin/gh"
export PATH="$TMPROOT/bin:$PATH"

reset_state() {
    cat > "$STUB_STATE" <<'JSON'
{"state":"OPEN","head":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","mergeable":"MERGEABLE","labels":["fleet:approved"],"calls":[],"events":[{"event":"head_ref_force_pushed","commit_id":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","created_at":"2026-01-01T00:00:00Z"},{"event":"base_ref_changed","created_at":"2026-01-01T00:01:00Z"}]}
JSON
    rm -rf "$FLEET_STATE_DIR/stranded-pr-repair" "$FLEET_STATE_DIR/merger-retry-at"
}

calls() {
    python3 -c 'import json,os; print(" ".join(json.load(open(os.environ["STUB_STATE"]))["calls"]))'
}

echo "T1: a stranded head is closed and reopened once"
reset_state
"$SUBJECT" --auto --rearm-trigger >/dev/null 2>&1
assert_eq "$(calls)" "close reopen" "one close followed by one reopen"
assert_eq "$(python3 -c 'import json,os; s=json.load(open(os.environ["STUB_STATE"])); print(s["state"], s["head"], ",".join(s["labels"]))')" \
    "OPEN aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa fleet:approved" \
    "head, labels and open state are preserved"
"$SUBJECT" --auto --rearm-trigger >/dev/null 2>&1
assert_eq "$(calls)" "close reopen" "the repaired retarget is not closed again"

echo "T2: an in-progress run defers without closing"
reset_state
python3 -c 'import json,os; p=os.environ["STUB_STATE"]; s=json.load(open(p)); s["inflight"]=True; json.dump(s,open(p,"w"))'
T2_LOG=$("$SUBJECT" --auto --rearm-trigger 2>&1)
assert_eq "$(calls)" "" "in-progress run is left alone"
if [[ -s "$FLEET_STATE_DIR/merger-retry-at" ]]; then
    ok "in-progress skip keeps a retry deadline"
else
    bad "in-progress skip lost its retry deadline: $T2_LOG"
fi

echo "T3: a failed close memo never reopens a later human close"
reset_state
python3 -c 'import json,os; p=os.environ["STUB_STATE"]; s=json.load(open(p)); s["close_fails"]=True; json.dump(s,open(p,"w"))'
"$SUBJECT" --auto --rearm-trigger >/dev/null 2>&1
assert_eq "$(calls)" "close comment" "refused close is recorded and commented once"
python3 -c 'import json,sys; p=sys.argv[1]; s=json.load(open(p)); s["commented"]=False; json.dump(s,open(p,"w"))' "$FLEET_STATE_DIR/stranded-pr-repair/engine-44.json"
"$SUBJECT" --auto --rearm-trigger >/dev/null 2>&1
"$SUBJECT" --auto --rearm-trigger >/dev/null 2>&1
assert_eq "$(calls)" "close comment" "failed close is not retried or re-commented"
assert_eq "$(jq -r '.status' "$FLEET_STATE_DIR/stranded-pr-repair/engine-44.json")" \
    "failed" "repeated passes preserve the failed memo"
python3 -c 'import json,os; p=os.environ["STUB_STATE"]; s=json.load(open(p)); s["state"]="CLOSED"; s["close_fails"]=False; json.dump(s,open(p,"w"))'
"$SUBJECT" --auto --rearm-trigger >/dev/null 2>&1
assert_eq "$(calls)" "close comment" "failure memo does not reopen a human-closed PR"

echo "T4: a failed reopen is recovered by the next pass"
reset_state
python3 -c 'import json,os; p=os.environ["STUB_STATE"]; s=json.load(open(p)); s["reopen_failures"]=1; json.dump(s,open(p,"w"))'
"$SUBJECT" --auto --rearm-trigger >/dev/null 2>&1
assert_eq "$(calls)" "close reopen comment" "failed reopen leaves recovery evidence"
"$SUBJECT" --auto --rearm-trigger >/dev/null 2>&1
assert_eq "$(calls)" "close reopen comment reopen" "next pass settles the closed record first"

echo "T5: dry-run performs no mutation"
reset_state
"$SUBJECT" --auto --rearm-trigger --dry-run >/dev/null 2>&1
assert_eq "$(calls)" "" "dry-run neither closes nor reopens"

echo "T6: a head that ran its lints while stacked is reopened once for the workflow it owes"
unbuilt() {  # <base change event> [<extra state, a JSON object>]
    reset_state
    python3 - "$1" "${2:-}" <<'PY'
import json, os, sys
path = os.environ["STUB_STATE"]
state = json.load(open(path))
state["unbuilt"] = True
state["events"] = [{"event": sys.argv[1], "created_at": "2026-01-01T00:01:00Z"}]
state.update(json.loads(sys.argv[2] or "{}"))
json.dump(state, open(path, "w"))
PY
}
for event in base_ref_changed automatic_base_change_succeeded; do
    for extra in '{}' '{"skipped":true}'; do
        unbuilt "$event" "$extra"
        "$SUBJECT" --auto --rearm-trigger >/dev/null 2>&1
        assert_eq "$(calls)" "close reopen" "$event $extra: one close followed by one reopen"
        "$SUBJECT" --auto --rearm-trigger >/dev/null 2>&1
        assert_eq "$(calls)" "close reopen" "$event $extra: the reopened head is not closed again"
    done
done
# 2026-01-01T00:01:00Z is 1767225660.
unbuilt base_ref_changed
FLEET_REBASE_NOW=1767225900 "$SUBJECT" --auto --rearm-trigger >/dev/null 2>&1
assert_eq "$(calls)" "" "nothing is closed inside the delivery window"
FLEET_REBASE_NOW=1767225961 "$SUBJECT" --auto --rearm-trigger >/dev/null 2>&1
assert_eq "$(calls)" "close reopen" "the same head is repaired once the window has passed"
for extra in '{"base":"claude/1-parent"}' '{"labels":["fleet:claim-host"]}' \
        '{"labels":["fleet:wip"]}' '{"inflight":true}' '{"events":[]}' '{"changed_files":2}'; do
    unbuilt base_ref_changed "$extra"
    "$SUBJECT" --auto --rearm-trigger >/dev/null 2>&1
    assert_eq "$(calls)" "" "left alone: $extra"
done

summarize
