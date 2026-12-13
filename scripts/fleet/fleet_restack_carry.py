#!/usr/bin/env python3
"""Carry required-check results onto a stacked PR head whose patch did not change.

When a native stack's parent merges, GitHub retargets the child and rebases it
server-side: the child gets a new head commit with no check runs, although its
own commits are byte-for-byte the patches that already passed. Branch
protection reads required checks by head commit, so the child waits for every
required workflow to run again.

`carry` (run by `.github/workflows/restack-carry.yml` on `synchronize`) proves
the push replayed the child's commits unchanged, then copies the old head's
passing required checks onto the new head as completed check runs created
with the workflow's own GitHub Actions token — the app branch protection
requires them from — and writes one `restack-carry` provenance check last.
`fleet-decisions` follows that provenance check to the old head's runs.

The proof, every arm of which carries nothing when it fails:
  * the push is not a fast-forward and BEFORE is readable;
  * N = commits in BASE_SHA..AFTER is non-zero, and OLD_BASE = BEFORE~N;
  * OLD_BASE matches an anchor read independently of BEFORE: an ancestor of
    the current base (the base only moved forward), the head of the merged
    parent the PR was retargeted off, or the commit the parent was
    force-pushed from when it moved to BASE_SHA. Without the anchor, a restack
    that dropped a child commit reads as an N-commit range whose bottom commit
    is the dropped one, and range-diff would call it equal;
  * `git range-diff OLD_BASE..BEFORE BASE_SHA..AFTER` prints exactly N rows,
    each `k: <sha> = k: <sha>` with matching ordinals. The exit status is no
    reading: range-diff exits 0 on unequal ranges.

Usage (environment from the synchronize payload):
  REPO HEAD_REPO PR_NUMBER BEFORE AFTER BASE_SHA BASE_REF GH_TOKEN
  fleet_restack_carry.py carry     # prove, then publish; prints carried=true|false
  fleet_restack_carry.py prove     # proof only, no API writes beyond reads

Exit 0 on every decided path (the decision is stdout); 2 on a malformed
environment.
"""

import json
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fleet_github  # noqa: E402

ACTIONS_APP_ID = 15368
REQUIRED_CONTEXTS = ("comment-refs", "instruction-size", "no-plan-files",
                     "closes-lint", "whitespace")
PROTECTED_BRANCH = "master"
MARKER_NAME = "restack-carry"
EXTERNAL_PREFIX = "restack-carry:"
ANCHOR_ATTEMPTS = 3
ANCHOR_RETRY_SECONDS = 10

SHA_RE = re.compile(r"^[0-9a-f]{40}$")
ROW_RE = re.compile(r"^\s*(\d+|-+):\s+([0-9a-f]+|-+)\s+([=!<>])\s+(\d+|-+):\s+([0-9a-f]+|-+)(\s|$)")

ANCHOR_QUERY = """
query($owner: String!, $name: String!, $number: Int!, $base: String!) {
  repository(owner: $owner, name: $name) {
    pullRequest(number: $number) {
      timelineItems(last: 20,
                    itemTypes: [BASE_REF_CHANGED_EVENT, AUTOMATIC_BASE_CHANGE_SUCCEEDED_EVENT]) {
        nodes {
          __typename
          ... on BaseRefChangedEvent { previousRefName currentRefName }
          ... on AutomaticBaseChangeSucceededEvent { oldBase newBase }
        }
      }
    }
    pullRequests(headRefName: $base, first: 5) {
      nodes {
        timelineItems(last: 20, itemTypes: [HEAD_REF_FORCE_PUSHED_EVENT]) {
          nodes { ... on HeadRefForcePushedEvent { beforeCommit { oid } afterCommit { oid } } }
        }
      }
    }
  }
}
"""

MERGED_PARENT_QUERY = """
query($owner: String!, $name: String!, $head: String!) {
  repository(owner: $owner, name: $name) {
    pullRequests(headRefName: $head, states: [MERGED], first: 5) {
      nodes { headRefOid }
    }
  }
}
"""


class ApiError(Exception):
    pass


class GitHub:
    """REST and GraphQL through `gh api`. Every failure raises ApiError."""

    def _gh(self, args, body=None):
        try:
            run = fleet_github.run(["api", *args], input=body, capture_output=True,
                                   text=True, timeout=60)
        except (OSError, subprocess.TimeoutExpired) as e:
            raise ApiError(str(e)) from e
        if run.returncode != 0:
            last = run.stderr.strip().splitlines()[-1:] or [f"exit {run.returncode}"]
            raise ApiError(last[0])
        try:
            return json.loads(run.stdout) if run.stdout.strip() else None
        except ValueError as e:
            raise ApiError("not JSON") from e

    def rest(self, method, path, body=None):
        args = ["-X", method, path]
        if body is not None:
            args += ["--input", "-"]
        return self._gh(args, json.dumps(body) if body is not None else None)

    def graphql(self, query, variables):
        args = ["graphql", "-f", f"query={query}"]
        for key, value in variables.items():
            args += ["-F" if isinstance(value, int) else "-f", f"{key}={value}"]
        return self._gh(args)


def git(cwd, *args):
    return subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True)


def git_ok(cwd, *args):
    return git(cwd, *args).returncode == 0


def parse_range_diff(text, count):
    """`(equal, reason)` for range-diff output over two `count`-commit ranges."""
    lines = [line for line in text.splitlines() if line.strip()]
    if not lines:
        return False, "range-diff printed nothing"
    for k, line in enumerate(lines, start=1):
        row = ROW_RE.match(line)
        if row is None:
            return False, f"range-diff line {k} is not a pair row: {line.strip()[:80]}"
        if row.group(3) != "=":
            return False, f"range-diff row {k} is `{row.group(3)}`, not `=`"
        if row.group(1) != str(k) or row.group(4) != str(k):
            return False, f"range-diff row {k} pairs {row.group(1)} with {row.group(4)}"
    if len(lines) != count:
        return False, f"range-diff printed {len(lines)} row(s) for {count} commit(s)"
    return True, f"{count} commit(s), every range-diff row `=`"


def recover_old_base(cwd, before, after, base_sha):
    """`(old_base, n, reason)`; old_base is None when the push is no restack."""
    if not git_ok(cwd, "cat-file", "-e", f"{before}^{{commit}}"):
        git(cwd, "fetch", "--no-tags", "--quiet", "origin", before)
    for sha, label in ((before, "BEFORE"), (after, "AFTER"), (base_sha, "BASE_SHA")):
        if not git_ok(cwd, "cat-file", "-e", f"{sha}^{{commit}}"):
            return None, None, f"{label} {sha} unavailable"
    if git_ok(cwd, "merge-base", "--is-ancestor", before, after):
        return None, None, "fast-forward push: commits were added, nothing was restacked"
    count = git(cwd, "rev-list", "--count", f"{base_sha}..{after}")
    n = int(count.stdout.strip()) if count.returncode == 0 and count.stdout.strip() else 0
    if n == 0:
        return None, None, "AFTER has no commits above the current base"
    old = git(cwd, "rev-parse", "--verify", "--quiet", f"{before}~{n}^{{commit}}")
    if old.returncode != 0 or not old.stdout.strip():
        return None, n, f"BEFORE has fewer than {n} ancestors"
    return old.stdout.strip(), n, ""


def graphql_anchors(api, repo, pr_number, base_ref, base_sha):
    """The `(kind, sha)` pairs GitHub records as the PR's previous base tip."""
    owner, name = repo.split("/", 1)
    data = api.graphql(ANCHOR_QUERY, {"owner": owner, "name": name,
                                      "number": int(pr_number), "base": base_ref})
    repo_data = ((data or {}).get("data") or {}).get("repository") or {}
    anchors = []
    for parent in (repo_data.get("pullRequests") or {}).get("nodes") or []:
        pushes = [node for node in ((parent.get("timelineItems") or {}).get("nodes") or [])
                  if node and (node.get("afterCommit") or {}).get("oid") == base_sha]
        if pushes:
            anchors.append(("parent force-pushed to the base",
                            (pushes[-1].get("beforeCommit") or {}).get("oid")))
    events = (((repo_data.get("pullRequest") or {}).get("timelineItems") or {})
              .get("nodes") or [])
    changes = [(e.get("previousRefName") or e.get("oldBase"),
                e.get("currentRefName") or e.get("newBase")) for e in events if e]
    changes = [(old, new) for old, new in changes if old and new == base_ref]
    if changes:
        merged = api.graphql(MERGED_PARENT_QUERY, {"owner": owner, "name": name,
                                                   "head": changes[-1][0]})
        for parent in ((((merged or {}).get("data") or {}).get("repository") or {})
                       .get("pullRequests") or {}).get("nodes") or []:
            anchors.append(("merged parent's head", parent.get("headRefOid")))
    return [(kind, sha) for kind, sha in anchors if sha]


def prove(api, cwd, env, sleep=time.sleep):
    """`(proof, reason)`; proof is a dict when the restack is patch-equal."""
    before, after, base_sha = env["BEFORE"], env["AFTER"], env["BASE_SHA"]
    old_base, n, reason = recover_old_base(cwd, before, after, base_sha)
    if old_base is None:
        return None, reason
    anchor = None
    if git_ok(cwd, "merge-base", "--is-ancestor", old_base, base_sha):
        anchor = "ancestor of the current base"
    else:
        for attempt in range(ANCHOR_ATTEMPTS):
            try:
                found = graphql_anchors(api, env["REPO"], env["PR_NUMBER"],
                                        env["BASE_REF"], base_sha)
            except ApiError as e:
                return None, f"anchor read failed: {e}"
            anchor = next((kind for kind, sha in found if sha == old_base), None)
            if anchor or attempt + 1 == ANCHOR_ATTEMPTS:
                break
            sleep(ANCHOR_RETRY_SECONDS)
    if anchor is None:
        return None, f"old base {old_base[:9]} (BEFORE~{n}) matches no recorded previous base"
    diff = git(cwd, "range-diff", "--no-color", f"{old_base}..{before}", f"{base_sha}..{after}")
    if diff.returncode != 0:
        return None, f"range-diff exited {diff.returncode}"
    equal, reason = parse_range_diff(diff.stdout, n)
    if not equal:
        return None, reason
    return {"before": before, "after": after, "old_base": old_base, "new_base": base_sha,
            "commits": n, "anchor": anchor}, reason


def protection_matches(api, repo):
    branch = api.rest("GET", f"repos/{repo}/branches/{PROTECTED_BRANCH}") or {}
    checks = (((branch.get("protection") or {}).get("required_status_checks") or {})
              .get("checks")) or []
    live = {(c.get("context"), c.get("app_id")) for c in checks}
    return live == {(context, ACTIONS_APP_ID) for context in REQUIRED_CONTEXTS}


def check_runs(api, repo, sha, name):
    body = api.rest("GET", f"repos/{repo}/commits/{sha}/check-runs"
                           f"?check_name={name}&filter=all&per_page=100") or {}
    return [run for run in body.get("check_runs") or []
            if (run.get("app") or {}).get("id") == ACTIONS_APP_ID and run.get("name") == name]


def source_run(api, repo, sha, context):
    """The run that is `context`'s reading on `sha`, or None when it is not a pass.

    A workflow's own run supersedes a carried copy once it completes: a fresh
    failure on that head is never masked by the copy created after it."""
    runs = check_runs(api, repo, sha, context)
    own = [r for r in runs if not (r.get("external_id") or "").startswith(EXTERNAL_PREFIX)]
    carried = [r for r in runs if r not in own]
    own_done = [r for r in own if r.get("status") == "completed"]
    if own_done:
        pick = max(own_done, key=lambda r: r["id"])
    elif carried:
        pick = max(carried, key=lambda r: r["id"])
    else:
        return None
    if pick.get("status") != "completed" or pick.get("conclusion") != "success":
        return None
    return pick


def upsert(api, repo, after, name, external_id, details_url, title, summary):
    body = {"name": name, "head_sha": after, "status": "completed", "conclusion": "success",
            "external_id": external_id, "output": {"title": title, "summary": summary}}
    if details_url:
        body["details_url"] = details_url
    existing = [r for r in check_runs(api, repo, after, name)
                if r.get("external_id") == external_id]
    if existing:
        patch = {k: v for k, v in body.items() if k != "head_sha"}
        api.rest("PATCH", f"repos/{repo}/check-runs/{max(r['id'] for r in existing)}", patch)
    else:
        api.rest("POST", f"repos/{repo}/check-runs", body)


def publish(api, repo, proof):
    """`(carried, reason)`. Reads every source before the first write; the
    provenance marker is written only after every context copy succeeded."""
    before, after = proof["before"], proof["after"]
    try:
        if not protection_matches(api, repo):
            return False, (f"{PROTECTED_BRANCH} protection no longer requires exactly "
                           f"{', '.join(REQUIRED_CONTEXTS)} from app {ACTIONS_APP_ID}")
        sources = {}
        for context in REQUIRED_CONTEXTS:
            run = source_run(api, repo, before, context)
            if run is None:
                return False, f"{context} has no passing app-{ACTIONS_APP_ID} run on {before[:9]}"
            sources[context] = run
        for context, run in sources.items():
            upsert(api, repo, after, context, f"{EXTERNAL_PREFIX}{context}:{before}",
                   run.get("html_url") or run.get("details_url"),
                   f"Carried from {before[:9]}",
                   f"Patch-equal restack of {before} ({proof['commits']} commit(s), every "
                   f"range-diff row `=`). Source run: {run.get('html_url') or run['id']}.")
        summary = "\n".join([
            f"source-head: {before}",
            f"old-base: {proof['old_base']}",
            f"new-base: {proof['new_base']}",
            f"anchor: {proof['anchor']}",
            f"commits: {proof['commits']}",
            *(f"carried: {c} <- {sources[c].get('html_url') or sources[c]['id']}"
              for c in REQUIRED_CONTEXTS)])
        upsert(api, repo, after, MARKER_NAME, f"{EXTERNAL_PREFIX}{before}", None,
               f"Required checks carried from {before[:9]}", summary)
    except ApiError as e:
        return False, f"GitHub API: {e}"
    return True, f"carried {len(REQUIRED_CONTEXTS)} context(s) from {before[:9]}"


REQUIRED_ENV = ("REPO", "PR_NUMBER", "BEFORE", "AFTER", "BASE_SHA", "BASE_REF")


def run(command, env, api, cwd, sleep=time.sleep):
    """`(carried, reason)` for one synchronize event."""
    if env.get("HEAD_REPO", env["REPO"]) != env["REPO"]:
        return False, "fork head: its token cannot write checks"
    try:
        proof, reason = prove(api, cwd, env, sleep)
    except ApiError as e:
        return False, f"GitHub API: {e}"
    if proof is None:
        return False, reason
    print(f"restack proof: {reason}; anchor: {proof['anchor']}", file=sys.stderr)
    if command == "prove":
        return True, reason
    return publish(api, env["REPO"], proof)


def main(argv):
    if len(argv) != 2 or argv[1] not in ("carry", "prove"):
        print(__doc__, file=sys.stderr)
        return 2
    missing = [k for k in REQUIRED_ENV if not os.environ.get(k)]
    bad = [k for k in ("BEFORE", "AFTER", "BASE_SHA")
           if os.environ.get(k) and not SHA_RE.match(os.environ[k])]
    if missing or bad:
        print(f"fleet_restack_carry: missing {missing} malformed {bad}", file=sys.stderr)
        return 2
    carried, reason = run(argv[1], dict(os.environ), GitHub(), os.getcwd())
    print(f"restack carry: {reason}", file=sys.stderr)
    print(f"carried={'true' if carried else 'false'}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
