# The interrupted-review fixture. Sourced, never executed, with SCRIPT_DIR set:
#
#     source "$(dirname "$0")/lib_pending_review.sh"
#     pending_review_json <commit> [<agent>] > reviews.json

# A PR's REST reviews list holding one pending review of <commit>: the journal
# an edge-proven `fleet-review-verdict --submit` by mac/<agent> leaves behind.
pending_review_json() {
    PYTHONPATH="$SCRIPT_DIR" python3 - "$1" "${2:-pool-1}" <<'PY'
import json, sys
import fleet_review_replay as replay
head, agent = sys.argv[1:]
journal = {"v": 1, "dispatch": "d1", "agent": agent, "host": "mac", "head": head,
           "edge": "verdict-approve", "cursor": {"id": 0, "n": 0}, "labels": [],
           "phase": "edge-proven", "suffix": [5]}
print(json.dumps([{"id": 9, "state": "PENDING", "user": {"login": "jakildev"}, "commit_id": head,
                   "body": replay.render_journal(journal, "**Verdict:** approve")}]))
PY
}
