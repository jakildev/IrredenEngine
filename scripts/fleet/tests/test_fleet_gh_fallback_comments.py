"""Comment recovery includes Python subprocess failures and shell heredoc callers."""
import json
import re
import subprocess
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
import fleet_gh_fallback as fallback  # noqa: E402
import fleet_github as gh  # noqa: E402

ARGS = gh.comment_args("issue", "8", "--repo", "owner/example", "--body", "Message\r\n")
URL = "https://example.invalid/c"


def row(login="jakildev"):
    return {"body": "Message  \n", "user": {"login": login}, "html_url": URL,
            "created_at": "2099-01-01T00:00:00Z"}


class Comments(unittest.TestCase):
    def run_case(self, reads, *, timeout=False, rest=False):
        posts = []
        def stub(args, **kwargs):
            if args[1:3] in (ARGS[:2], ["api", "-X"]):
                posts.append(args)
                if len(posts) == 1:
                    if timeout:
                        raise subprocess.TimeoutExpired(args, 1)
                    return subprocess.CompletedProcess(args, 124, b"", b"timeout")
                return subprocess.CompletedProcess(args, 0, URL.encode() + b"\n", b"")
            self.assertEqual(args[1], "api")
            self.assertIn("comments?per_page=100&since=", args[2])
            self.assertEqual(args[3:], ["--paginate"])
            data = reads.pop(0)
            return subprocess.CompletedProcess(args, int(data is None), json.dumps(data), "")
        with patch.object(gh, "argv", lambda args, *a, **k: ["stub", *args]), \
                patch.object(subprocess, "run", stub), patch.object(fallback.time, "sleep"):
            if rest:
                self.assertEqual(fallback.translate(ARGS), (URL + "\n").encode())
            else:
                result = gh.run(ARGS, capture_output=True, text=True)
                if result.returncode:
                    self.assertIn("outcome unknown", result.stderr)
                    return -len(posts)
                self.assertEqual(result.stdout, URL + "\n")
        return len(posts)

    def test_landed(self):
        self.assertEqual(self.run_case([[row()]]), 1)
        self.assertEqual(self.run_case([[], [row()]], timeout=True), 1)
        self.assertEqual(self.run_case([[row()]], rest=True), 1)

    def test_no_match_or_failed_read(self):
        self.assertEqual(self.run_case([[row("outsider")], []]), 2)
        self.assertEqual(self.run_case([[], None]), -1)

    def test_no_bypass_in_python_or_heredocs(self):
        pattern = re.compile(r"""[\[(]\s*['"](?:pr|issue)['"]\s*,\s*['"]comment['"]""")
        self.assertRegex("['issue', 'comment', n]", pattern)
        for path in ROOT.glob("fleet*"):
            if not path.is_file() or path.name in ("fleet_github.py", "fleet_gh_fallback.py"):
                continue
            self.assertNotRegex(path.read_text(), pattern, path.name)


if __name__ == "__main__":
    unittest.main()
