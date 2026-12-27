"""Cross-host waits through the scout's real projections, slices and trigger files."""

import importlib.machinery
import importlib.util
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
import fleet_task_class as election  # noqa: E402

loader = importlib.machinery.SourceFileLoader("scout", str(ROOT / "fleet-state-scout"))
scout = importlib.util.module_from_spec(importlib.util.spec_from_loader("scout", loader))
loader.exec_module(scout)
HEAD = "a" * 40
NOW = 1800000000
LANES = {
    "feedback": ("worker", ["fleet:needs-fix"]),
    "stack": ("worker", ["fleet:queued", "fleet:opus", "fleet:blocked"]),
    "first": ("sonnet-reviewer", []),
    "final": ("opus-reviewer", ["fleet:needs-opus-recheck"]),
    "smoke": ("smoke-worker", ["fleet:approved", "fleet:needs-macos-smoke"]),
    "merge": ("merger", ["fleet:approved"]),
}


class Waits(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.hosts = [Path(tmp.name) / name for name in ("leader", "follower")]
        self.run_state = "queued"

    def fixture(self, lane, run=False):
        self.role, labels = LANES[lane]
        kind = "review" if lane in ("first", "final") else lane
        self.line = f"{kind}:engine:42" + (":77" if lane == "stack" else "")
        self.pr = dict(number=42, headRefName="child", headRefOid=HEAD, labels=list(labels),
                       updatedAt="2027-01-15T08:00:00Z", checks="green", mergeable="MERGEABLE")
        data = {"prs": [self.pr]}
        self.state = {"repos": {"engine": data}, "generated_at": self.pr["updatedAt"]}
        self.directory = "prs"
        if lane == "merge":
            self.pr["baseRefName"] = "parent"
            data["prs"].append(dict(self.pr, number=70, headRefName="parent", baseRefName="master"))
        if lane == "stack":
            self.directory = "issues"
            self.pr.update(number=77, labels=[])
            issue = dict(number=42, title="stack", labels=[{"name": name} for name in labels],
                         body="**Model:** opus\n**Blocked by:** #77",
                         updated_at=self.pr["updatedAt"])
            with patch.object(scout, "_rest_list", return_value=[issue]):
                data["tasks"] = scout.fetch_task_queue("jakildev/IrredenEngine")
            task = data["tasks"]["open"][0]
            task["stackable_blocker_pr"] = {"number": 77}
            self.assertNotEqual(task.get("labels"), labels)
        marker = "run 9" if run else "head " + HEAD
        body = (f"declined: {self.role}/opus @mac-pool-2 [wait-{marker}] waiting\n"
                f"fleet-wait {json.dumps([self.line, sorted(labels)])}")
        self.comment = dict(id="IC_one", author={"login": "jakildev"},
                            createdAt="2027-01-15T07:29:00Z", body=body)
        self.detail = dict(labels=list(labels), comments=[])
        scout.fleet_trust.mark_screened(self.detail)

    def publish_from_follower(self):
        if not hasattr(scout, "decline_waits"):
            self.detail["comments"] = [self.comment]
            return
        thread = []

        def api(slug, path, *args, **kwargs):
            if path.endswith("?per_page=100"):
                return thread
            if path.endswith("/comments"):
                self.assertFalse(thread)
                body = args[1].removeprefix("body=")
                thread.append(dict(id=1, user={"login": "jakildev"},
                                   created_at=self.comment["createdAt"], body=body))
                self.detail["comments"] = [dict(self.comment, body=body)]
                return
            if path == "issues/42":
                return {"labels": self.detail["labels"]}
            self.assertEqual(path, "pulls/" + self.line.split(":")[-1])
            return {"labels": self.pr["labels"], "head": {"sha": HEAD}, "mergeable": True}

        with patch.object(scout.fleet_decline, "api", api), \
                patch("time.time", return_value=NOW - 1860):
            comment = f"declined: {self.role}/opus @mac-pool-2 waiting"
            scout.fleet_decline.publish("jakildev/IrredenEngine", self.line, self.role,
                                        "mac-pool-2", "head", HEAD, comment, self.hosts[1])
        self.assertEqual(len(thread), 1)

    def poll_run(self, slug, path, status_out):
        self.assertEqual(path, "actions/runs/9")
        if self.run_state == "missing":
            status_out["http_status"] = 404
        return True, json.dumps({"status": self.run_state}) if self.run_state else None

    def poll(self, host):
        paths = {name.upper() + "_DIR": host / name for name in
                 ("prs", "issues", "seen", "triggers", "projections")}
        for path in paths.values():
            path.mkdir(parents=True, exist_ok=True)
        with patch.multiple(scout, **paths, STATE_DIR=host, conditional_get=self.poll_run), \
                patch.dict(os.environ, FLEET_STATE_DIR=str(host), FLEET_TEST_HOST="mac"):
            if host == self.hosts[0]:
                (host / "state.json").write_text(json.dumps(self.state))
                path = host / self.directory / "engine" / "42.json"
                path.parent.mkdir(exist_ok=True)
                path.write_text(json.dumps(self.detail))
            else:
                topology = scout.fleet_poll_topology
                _, payload = topology.build_bundle(self.hosts[0])
                topology.apply_bundle_detail_caches(host, topology.parse_bundle(payload)["files"])
            projection = scout.PROJECTORS[self.role](self.state)
            sliced = scout.SLICERS[self.role](self.state)
            if hasattr(scout, "decline_waits"):
                waits = scout.decline_waits(self.state, NOW)
                available = scout.filter_waits(self.role, projection, sliced, waits)
            (host / "projections" / (self.role + ".json")).write_text(json.dumps(sliced))
            scout.update_role_trigger(self.role, projection)
            if hasattr(scout, "wake_cleared"):
                scout.wake_cleared(self.role, waits, available)
            trigger = host / "triggers" / self.role
            fired = trigger.exists()
            trigger.unlink(missing_ok=True)
            if self.role == "worker":
                picks = election.pick(sliced, "opus", False)
                picks += election.pick(sliced, "sonnet", False)
            elif self.role == "merger":
                self.assertIn(42, [pr["number"] for pr in sliced["prs"]])
                picks = [f"merge:engine:{pr['number']}" for pr in sliced["merger_candidates"]]
            else:
                picks = election.pick_role(sliced, self.role)
            if self.line not in picks and self.role != "merger":
                self.assertFalse(projection)
            return self.line in picks, fired

    def both(self, offered, fired):
        for host in self.hosts:
            self.assertEqual(self.poll(host), (offered, fired), (host, self.line))

    def timeline(self, lane, observed):
        self.fixture(lane)
        for host in self.hosts:
            self.assertTrue(self.poll(host)[0])
        self.publish_from_follower()
        if observed:
            self.both(False, False)
        self.pr["headRefOid"] = "b" * 40
        self.both(True, True)
        self.both(True, False)

    def test_stack_changes_base(self):
        self.fixture("stack")
        self.publish_from_follower()
        self.both(False, False)
        task = self.state["repos"]["engine"]["tasks"]["open"][0]
        task["stackable_blocker_pr"]["number"] = 78
        self.line = "stack:engine:42:78"
        self.both(True, True)

    def test_trust_age_and_duplicate_order(self):
        self.fixture("feedback")
        self.detail["comments"] = [
            dict(self.comment, id="later", createdAt="2027-01-15T07:55:00Z"), self.comment]
        self.both(False, False)
        self.detail["comments"] = [dict(self.comment, author={"login": "outside"})]
        self.both(True, True)
        self.detail["comments"] = [dict(self.comment, createdAt="2027-01-07T00:00:00Z")]
        self.both(True, True)
        self.both(True, False)

    def test_auto_merge_projection(self):
        self.fixture("merge")
        self.state["automerge_lane"] = {"engine": {"authors": ["jakildev"], "smoke_waits": False}}
        self.pr.update(baseRefName="master", author="jakildev", isCrossRepository=False)
        projection = scout.project_merger(self.state)
        self.assertTrue(projection)
        sliced = scout.slice_merger(self.state)
        if hasattr(scout, "filter_waits"):
            scout.filter_waits(self.role, projection, sliced,
                               [dict(role=self.role, target=self.line, held=True)])
        self.assertTrue(projection)
        self.assertIn(42, [row["number"] for row in sliced["prs"]])

    def test_run(self):
        self.fixture("feedback", run=True)
        self.detail["comments"] = [self.comment]
        for status in ("queued", "in_progress", None):
            self.run_state = status
            self.both(False, False)
        self.run_state = "completed"
        self.both(True, True)
        self.run_state = "queued"
        self.both(False, False)
        self.run_state = "missing"
        self.both(True, True)

    def test_label_change(self):
        self.fixture("feedback")
        self.detail["comments"] = [self.comment]
        self.both(False, False)
        self.pr["labels"].append("human:needs-fix")
        self.both(True, True)

    def test_renewed_hold(self):
        self.fixture("merge")
        self.detail["comments"] = [self.comment]
        self.both(False, False)
        self.pr["labels"].append("fleet:has-nits")
        self.both(True, True)
        self.pr["labels"].pop()
        self.both(False, False)
        self.pr["headRefOid"] = "b" * 40
        for host in self.hosts:
            (host / "triggers/merger").write_text("merge:engine:70\n")
        self.both(True, True)
        self.both(True, True)
        self.both(True, False)


for lane in LANES:
    for observed in (True, False):
        setattr(Waits, f"test_{lane}_{observed}",
                lambda self, lane=lane, observed=observed: self.timeline(lane, observed))

if __name__ == "__main__":
    unittest.main()
