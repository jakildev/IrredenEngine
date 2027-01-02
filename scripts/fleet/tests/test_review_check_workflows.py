"""Check review admission against the jobs in .github/workflows/."""
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "scripts/fleet"))

import fleet_checks_aggregate as aggregate  # noqa: E402
import fleet_owed_workflows as workflows  # noqa: E402
import fleet_review_checks as checks  # noqa: E402


class ReviewCheckWorkflows(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.on_pull_request = set()
        cls.on_every_head = set()
        for text in aggregate.workflow_texts(ROOT).values():
            if workflows.pull_request_filters(text) is None:
                continue
            jobs = workflows.job_conditions(text)
            cls.on_pull_request.update(jobs)
            if aggregate.runs_on_every_pr(text):
                cls.on_every_head.update(jobs)

    def test_required_jobs_run_on_every_head(self):
        self.assertFalse(checks.REQUIRED - self.on_every_head)

    def test_short_jobs_exist_on_pull_requests(self):
        self.assertFalse(checks.SHORT - self.on_pull_request)


if __name__ == "__main__":
    unittest.main()
