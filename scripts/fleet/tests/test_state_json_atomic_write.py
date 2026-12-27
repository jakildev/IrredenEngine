"""Tests for the atomic cache write + tolerant reader in fleet-state-scout.

`write_atomic` gives each call a unique temp via
`tempfile.mkstemp(dir=path.parent)` + fsync + os.replace, so two concurrent
writers on the same target (the 30s fleet-up scout tick racing a manual /
solo-architect scout run, or an overlong tick) never race on a single shared
temp name — a fixed temp name would let writer B os.replace a file writer A
is still mid-write into, exposing a truncated splice to a reader's
json.loads.

Covers:
  - write_atomic round-trips and leaves no temp behind (success + error paths);
  - write_pid_file publishes scout.pid the same way, and still records the pid
    when the replace is refused;
  - the cross-PROCESS race: many writers hammering one target with distinct
    complete payloads never expose a partial/spliced file to a raw reader;
  - read_json_retry returns on valid input, recovers when the file becomes valid
    mid-retry, and raises the last error (not a spurious one) when it never does.

The race is cross-process, not cross-thread — Python's GIL serialises enough
of a write_text that threads rarely interleave the way processes do. So the
concurrency case uses subprocess writers, each loading the real write_atomic
from the scout, with a large payload + many iterations tuned to exercise the
interleave window a shared temp name would expose.
"""
import glob
import importlib.machinery
import importlib.util
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

_SCRIPT = Path(__file__).parent.parent / "fleet-state-scout"


def _load_scout():
    loader = importlib.machinery.SourceFileLoader("fleet_state_scout", str(_SCRIPT))
    spec = importlib.util.spec_from_loader("fleet_state_scout", loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


_mod = _load_scout()
write_atomic = _mod.write_atomic
read_json_retry = _mod.read_json_retry

# A subprocess writer that drives the REAL write_atomic (loaded from the scout)
# in a tight loop with one writer-unique, complete payload. argv:
#   <scout-path> <target> <writer-id> <iters> <blob-bytes>
_WRITER_SRC = r"""
import importlib.machinery, importlib.util, json, sys
from pathlib import Path

scout_path, target, wid, iters, blob_bytes = (
    sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), int(sys.argv[5]))
loader = importlib.machinery.SourceFileLoader("fleet_state_scout", scout_path)
spec = importlib.util.spec_from_loader("fleet_state_scout", loader)
mod = importlib.util.module_from_spec(spec)
loader.exec_module(mod)

# Distinct, complete payload for this writer. The blob makes the write big
# enough to actually interleave; a spliced read is either invalid JSON or a
# wrong/short blob, both of which the parent detects.
payload = json.dumps(
    {"writer": wid, "blob": str(wid) * blob_bytes}, sort_keys=True) + "\n"
for _ in range(iters):
    mod.write_atomic(Path(target), payload)
"""


def _expected_payload(wid, blob_bytes):
    return json.dumps(
        {"writer": wid, "blob": str(wid) * blob_bytes}, sort_keys=True) + "\n"


class TestWriteAtomic(unittest.TestCase):
    def setUp(self):
        self._dir = tempfile.TemporaryDirectory()
        self.tmp = Path(self._dir.name)

    def tearDown(self):
        self._dir.cleanup()

    def test_roundtrip_and_no_temp_left(self):
        target = self.tmp / "state.json"
        payload = json.dumps({"a": 1, "b": [2, 3]}, sort_keys=True) + "\n"
        write_atomic(target, payload)
        self.assertEqual(target.read_text(), payload)
        # No leftover temp from the unique-name mkstemp path.
        self.assertEqual(sorted(glob.glob(str(self.tmp / "*.tmp"))), [])

    def test_replaces_existing_completely(self):
        target = self.tmp / "state.json"
        write_atomic(target, json.dumps({"old": True}) + "\n")
        new_payload = json.dumps({"new": True, "n": 42}) + "\n"
        write_atomic(target, new_payload)
        self.assertEqual(json.loads(target.read_text()), {"new": True, "n": 42})

    def test_write_atomic_disables_newline_translation(self):
        # A plain text-mode handle ("w") lets Windows translate the payload's
        # "\n" to "\r\n", so the on-disk file lands one byte over what a
        # caller computes from payload.encode("utf-8") (emit_state's
        # `size`). The CRLF-vs-LF divergence only reproduces on an actual
        # Windows host, so — to make the regression visible on every CI host
        # — this checks the open() call shape (binary mode, or newline="" if
        # text mode is kept) rather than the emergent OS behavior.
        target = self.tmp / "state.json"
        payload = "line one\nline two\n"
        captured = {}
        real_fdopen = _mod.os.fdopen

        def spy_fdopen(fd, mode, *args, **kwargs):
            captured["mode"] = mode
            captured["newline"] = kwargs.get("newline")
            return real_fdopen(fd, mode, *args, **kwargs)

        with patch.object(_mod.os, "fdopen", side_effect=spy_fdopen):
            write_atomic(target, payload)

        is_binary = "b" in captured["mode"]
        disables_translation = captured["newline"] == ""
        self.assertTrue(
            is_binary or disables_translation,
            f"write_atomic opened with mode={captured['mode']!r} "
            f"newline={captured['newline']!r} — a plain text-mode handle lets "
            "the OS translate \\n to \\r\\n on Windows, making the on-disk "
            "file larger than len(payload.encode('utf-8')) (#3061)")
        self.assertEqual(target.read_bytes(), payload.encode("utf-8"))

    def test_error_path_cleans_up_temp_and_keeps_old_file(self):
        target = self.tmp / "state.json"
        write_atomic(target, json.dumps({"keep": "me"}) + "\n")
        # os.replace blows up (target turned into a directory under it); the temp
        # must be unlinked and the prior file left intact.
        with patch.object(_mod.os, "replace", side_effect=OSError("boom")):
            with self.assertRaises(OSError):
                write_atomic(target, json.dumps({"lost": True}) + "\n")
        self.assertEqual(json.loads(target.read_text()), {"keep": "me"})
        self.assertEqual(sorted(glob.glob(str(self.tmp / "*.tmp"))), [])

    def test_concurrent_writers_never_expose_a_partial(self):
        target = self.tmp / "state.json"
        writer_py = self.tmp / "_writer.py"
        writer_py.write_text(_WRITER_SRC)

        n_writers = 4
        iters = 120
        blob_bytes = 120_000  # ~120 KB payload — big enough to interleave
        expected = {_expected_payload(w, blob_bytes) for w in range(n_writers)}

        # Pre-seed so the target always exists for the reader (atomic replace
        # never unlinks it, so it stays present for the whole run).
        target.write_text(_expected_payload(0, blob_bytes))

        procs = [
            subprocess.Popen(
                [sys.executable, str(writer_py), str(_SCRIPT), str(target),
                 str(w), str(iters), str(blob_bytes)])
            for w in range(n_writers)
        ]

        # Hammer the target with a RAW reader (no retry) while the writers run.
        # The unique-temp + atomic-replace guarantee means a raw read must ALWAYS
        # see one writer's complete payload — never a partial/spliced file.
        partial_reads = 0
        observed = set()
        reads = 0
        while any(p.poll() is None for p in procs):
            try:
                text = target.read_text()
                json.loads(text)  # raises on a truncated/spliced file
                observed.add(text)
                reads += 1
            except json.JSONDecodeError:
                partial_reads += 1
            except FileNotFoundError:
                partial_reads += 1

        for p in procs:
            self.assertEqual(p.wait(), 0, "writer subprocess crashed")

        self.assertEqual(partial_reads, 0,
                         "raw reader saw a torn/partial state.json")
        self.assertGreater(reads, 0, "reader never overlapped the writers")
        # Every complete snapshot the reader saw is exactly one writer's payload.
        self.assertTrue(observed.issubset(expected),
                        "reader saw a payload that was not any writer's complete output")
        # No temp files survive a clean run.
        self.assertEqual(sorted(glob.glob(str(self.tmp / "*.tmp"))), [])


class TestWritePidFile(unittest.TestCase):
    def setUp(self):
        self._dir = tempfile.TemporaryDirectory()
        self.addCleanup(self._dir.cleanup)
        self.pid_file = Path(self._dir.name) / "scout.pid"
        self.pid_file.write_text("11\n")
        self.own = f"{_mod.os.getpid()}\n"

    def test_old_pid_is_readable_until_the_new_one_is(self):
        seen = []
        real_replace = _mod.os.replace

        def spy_replace(src, dst):
            seen.append((self.pid_file.read_text(), Path(src).read_text()))
            real_replace(src, dst)

        with patch.object(_mod, "PID_FILE", self.pid_file), \
                patch.object(_mod.os, "replace", side_effect=spy_replace):
            _mod.write_pid_file()
        self.assertEqual(seen, [("11\n", self.own)])
        self.assertEqual(self.pid_file.read_text(), self.own)

    def test_refused_replace_still_records_the_pid(self):
        with patch.object(_mod, "PID_FILE", self.pid_file), \
                patch.object(_mod.os, "replace", side_effect=PermissionError("in use")) as replace:
            _mod.write_pid_file()
        replace.assert_called_once()
        self.assertEqual(self.pid_file.read_text(), self.own)
        self.assertEqual([p.name for p in self.pid_file.parent.iterdir()], ["scout.pid"])


class TestReadJsonRetry(unittest.TestCase):
    def setUp(self):
        self._dir = tempfile.TemporaryDirectory()
        self.tmp = Path(self._dir.name)

    def tearDown(self):
        self._dir.cleanup()

    def test_returns_parsed_on_valid_file(self):
        target = self.tmp / "state.json"
        data = {"ok": True, "xs": [1, 2, 3]}
        target.write_text(json.dumps(data))
        self.assertEqual(read_json_retry(target), data)

    def test_raises_last_error_when_never_valid(self):
        target = self.tmp / "state.json"
        target.write_text("{ not json")
        with self.assertRaises(json.JSONDecodeError):
            read_json_retry(target, attempts=3, backoff=0)

    def test_raises_filenotfound_when_absent(self):
        with self.assertRaises(FileNotFoundError):
            read_json_retry(self.tmp / "nope.json", attempts=2, backoff=0)

    def test_recovers_when_file_becomes_valid_mid_retry(self):
        target = self.tmp / "state.json"
        target.write_text("{ broken")  # invalid on the first attempt
        good = {"recovered": True}
        flipped = {"done": False}

        def fake_sleep(_):
            if not flipped["done"]:
                target.write_text(json.dumps(good))
                flipped["done"] = True

        with patch.object(_mod.time, "sleep", fake_sleep):
            self.assertEqual(read_json_retry(target, attempts=3, backoff=0.001), good)


if __name__ == "__main__":
    unittest.main()
