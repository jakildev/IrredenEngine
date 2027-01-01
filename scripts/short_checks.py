"""Grade committed HEAD as a prospective PR merge without touching the checkout."""
import argparse
import json
import os
import re
import shlex
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from collections import Counter
from pathlib import Path

from ratchet_registry import RATCHETS, lowers_only
from short_check_table import table

sys.path.insert(0, str(Path(__file__).resolve().parent / "fleet"))
import fleet_github  # noqa: E402


class Incomplete(Exception):
    pass


class Runner:
    def __init__(self, seconds=600):
        self.deadline = time.monotonic() + seconds

    def run(self, root, argv, env=None, *, require=True):
        remaining = self.deadline - time.monotonic()
        if remaining <= 0:
            raise TimeoutError("deadline expired")
        with subprocess.Popen(
            argv, cwd=root, env=env, start_new_session=True, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, text=True, errors="replace",
        ) as child:
            try:
                output = child.communicate(timeout=remaining)[0]
            except subprocess.TimeoutExpired:
                try:
                    os.killpg(child.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                child.wait()
                raise TimeoutError(f"deadline expired running {argv[0]}") from None
        if require and child.returncode:
            raise Incomplete(f"{' '.join(argv)}: {output.strip()}")
        return child.returncode, output

    def git(self, root, *args):
        return self.run(root, ["git", *args])[1].rstrip("\n")

    def checkout(self, source, root, commit):
        # Only objects are shared. Even merge-tree writes into the temporary repository.
        objects = self.git(source, "rev-parse", "--path-format=absolute", "--git-path", "objects")
        self.git(source, "init", "-q", str(root))
        (root / ".git/objects/info/alternates").write_text(objects + "\n")
        self.git(root, "checkout", "-q", "--detach", commit)

    def prepare(self, source, root, base):
        if self.git(source, "--no-optional-locks", "status", "--porcelain",
                    "--untracked-files=normal"):
            raise Incomplete("commit or remove unpublished edits before checking HEAD")
        base_sha = self.git(source, "rev-parse", "--verify", "--end-of-options", base + "^{commit}")
        head = self.git(source, "rev-parse", "HEAD")
        paths = self.git(source, "diff", "--no-renames", "--name-only", "-z",
                         f"{base_sha}...{head}", "--")
        self.checkout(source, root, base_sha)
        self.git(root, "update-ref", "refs/remotes/origin/target", base_sha)
        tree = self.git(root, "merge-tree", "--write-tree", base_sha, head).splitlines()[0]
        merge = self.git(root, "-c", "user.name=Checks", "-c", "user.email=checks@example.invalid",
                         "commit-tree", tree, "-p", base_sha, "-p", head, "-m", "Trial merge")
        self.git(root, "checkout", "-q", "--detach", merge)
        print(f"short checks: HEAD {head} against {base} {base_sha}", flush=True)
        return base_sha, head, set(paths.split("\0")) - {""}

    def allowed(self, root, number, head, base):
        if not number:
            return False
        argv = fleet_github.argv(["pr", "view", str(number), "--repo", "jakildev/IrredenEngine",
                                  "--json", "state,headRefOid,baseRefOid,labels"])
        pr = json.loads(self.run(root, argv)[1])
        return (pr["state"] == "OPEN" and pr["headRefOid"] == head and pr["baseRefOid"] == base
                and any(label["name"] == "human:baseline-raise" for label in pr["labels"]))

    def raised_baseline(self, root, check, changed):
        # A relaxed run can also spend stale headroom in an unchanged budget.
        command = shlex.split(check.command.replace("$SCRIPTS", "scripts"))
        if check.name == "cmake-ratchets":
            command = ["scripts/tighten_cmake_ratchets.py"]
        for entry in RATCHETS:
            if entry.path not in changed or not (root / entry.path).is_file():
                continue
            if not any(arg.endswith(".py") and arg in command for arg in entry.updater):
                continue
            if not self.git(root, "ls-tree", "--name-only", "HEAD^1", "--", entry.path):
                return True
            before = self.git(root, "show", f"HEAD^1:{entry.path}")
            if not lowers_only(entry.path, before, (root / entry.path).read_text())[0]:
                return True
        return False

    def pinned(self, root, name):
        requirements = (root / "requirements-dev.txt").read_text()
        match = re.search(rf"^{name}==([\d.]+)$", requirements, re.M)
        if not match:
            raise Incomplete(f"missing {name} pin in requirements-dev.txt")
        for tool in (Path.home() / ".venvs/irreden-dev/bin" / name, shutil.which(name)):
            if tool and Path(tool).is_file():
                rc, version = self.run(root, [str(tool), "--version"], require=False)
                if not rc and match[1] in version.split():
                    return str(tool)
        raise Incomplete(f"install {name}=={match[1]} from requirements-dev.txt")

    def execute(self, root, check, allow, temp, *, control=False):
        env = dict(os.environ, GITHUB_WORKSPACE=str(root), RUNNER_TEMP=str(temp),
                   SCRIPTS="scripts", BASE_REF="target", FORMAT_DIFF_BASE="HEAD^1",
                   AGAINST_ARGS="--against HEAD^1", RATCHET_ARGS="--against HEAD^1",
                   RATCHET_TIGHT_BASE=str(int(check.tight)),
                   RATCHET_ALLOW_BASELINE_RAISE=str(int(check.tight and allow)))
        if control and check.name == "shader-parity":
            env["RATCHET_ARGS"] = "--against HEAD"
        for key in ("BASH_ENV", "RUFF_OUTPUT_FORMAT", "RUFF_FIX", "RUFF_UNSAFE_FIXES"):
            env.pop(key, None)
        if check.pin:
            tool = self.pinned(root, check.pin)
            if check.pin == "ruff":
                env["PATH"] = str(Path(tool).parent) + os.pathsep + env["PATH"]
            else:
                env["CLANG_FORMAT_BIN"] = tool
        if check.name in {"header-checks", "header-suite", "cmake-ratchets",
                          "format-check", "format-suite"} and not shutil.which("cmake"):
            raise Incomplete("install CMake")
        if check.name.startswith("glsl") and not shutil.which("glslangValidator"):
            raise Incomplete("install glslangValidator (glslang-tools)")
        while True:
            rc, output = self.run(root, [shutil.which("bash") or "bash", "-eo", "pipefail",
                                         "-c", check.command], env, require=False)
            if rc != 75:
                break
            print(output, flush=True)
        if output:
            print(output.rstrip(), flush=True)
        if rc and check.name in {"glslang-version", "glsl-control"}:
            raise Incomplete("glslang version or planted shader control failed")
        if check.name == "format-check" and rc == 1 and "diff --git " not in output:
            raise Incomplete("formatter did not produce a patch, check CMake and the pin")
        if rc not in (0, 1) or re.search(
            r"(?m)^(?:fatal:|SKIP:|.*timed out after "
            r"|.*command not found|.*No such file or directory)", output
        ):
            raise Incomplete(f"check unavailable or tool error (exit {rc})")
        if rc and "Traceback (most recent call last):" in output and not re.search(
            r"(?m)^(?:FAIL|ERROR): |^::error title=fleet-tests failed suites::", output
        ):
            raise Incomplete("validator crashed")
        if rc and check.name == "pr-screenshots":
            output = self.git(root, "ls-files", "--", "docs/pr-screenshots")
        if rc and not output.strip():
            raise Incomplete("failure without diagnostic")
        return output if rc else ""

    def grade(self, source, base, number=None, checks=table):
        with tempfile.TemporaryDirectory(prefix="short-checks-") as directory:
            scratch = Path(directory)
            root, control = scratch / "merge", scratch / "base"
            base_sha, head, changed = self.prepare(source, root, base)
            allow = self.allowed(source, number, head, base_sha)
            status = 0
            for check in checks(root):
                if not check.selected(changed):
                    print(f"{check.name}: not run (paths excluded)")
                    continue
                try:
                    with tempfile.TemporaryDirectory(dir=scratch) as temp:
                        failure = self.execute(root, check, allow, temp)
                    result = "passed"
                    if failure:
                        result = "failed"
                        if (check.tight and check.relative and not allow
                                and self.raised_baseline(root, check, changed)):
                            with tempfile.TemporaryDirectory(dir=scratch) as temp:
                                if not self.execute(root, check, True, temp):
                                    result = "needs human:baseline-raise before merge"
                        elif not check.relative:
                            rows = findings(check.name, failure, root)
                            if not control.exists():
                                self.checkout(source, control, base_sha)
                            inherited = ""
                            if not introduced(check.command, root, control):
                                with tempfile.TemporaryDirectory(dir=scratch) as temp:
                                    inherited = self.execute(control, check, allow, temp,
                                                             control=True)
                            if inherited and not (rows - findings(check.name, inherited, control)):
                                result = "passed (inherited only)"
                        if result == "failed":
                            status = max(status, 1)
                except (Incomplete, OSError) as error:
                    result = f"not run ({error})"
                    status = 2
                print(f"{check.name}: {result}", flush=True)
            current = self.git(source, "rev-parse", "HEAD", base + "^{commit}")
            if current.splitlines() != [head, base_sha]:
                raise Incomplete("HEAD or the PR base moved during checks, rerun")
            return status


def introduced(command, root, base):
    """Whether the merge adds a script this check runs, so the base cannot run it."""
    return any((root / path).is_file() and not (base / path).is_file()
               for path in re.findall(r"[\w./-]+\.(?:py|sh|cmake)\b", command))


def findings(name, text, root):
    """Keep multiplicity: two occurrences of the same violation still cost two."""
    text = text.replace(str(root), ".")
    if name in {"plan-files", "pr-screenshots"}:
        folder = ".fleet/plans/" if name == "plan-files" else "docs/pr-screenshots/"
        rows = [line for line in text.splitlines() if line.startswith(folder)]
    elif name == "shader-parity":
        rows = [line for line in text.splitlines()
                if not line.startswith(("notice:", "twin added:", "shader_parity_audit:"))]
    elif name == "glsl-front-end":
        rows = re.findall(r"(?m)^FAIL .+(?:\n  .+)*", text)
    elif name == "header-checks":
        rows = re.findall(r"(?m)^CMake Error .+(?:\n(?:  .+|$))*", text)
    elif name == "state-mtime":
        rows = re.findall(r"(?m)^(.+:\d+: .+)$", text)
    elif name == "ruff":
        rows = re.findall(r"(?m)^(\w+\d+ .+\n\s*--> .+)", text)
    elif name == "fleet-fast":
        matches = re.findall(r"(?m)^::error title=fleet-tests failed suites::(.+)$", text)
        rows = matches[-1].split() if matches else []
        if any(not re.fullmatch(r"[\w.-]+@\d+", row) for row in rows):
            raise Incomplete("fleet suite failed without a stable failure identity")
    elif name.endswith("-suite") or name in {"rules-sweep", "workflow-contract"}:
        rows = re.findall(r"(?m)^\s*((?:FAIL|ERROR): .+)$", text)
    else:
        rows = [line.strip() for line in text.splitlines() if line.strip()
                and not line.startswith(("Found ", "Ran ", "lint_dependency_pins:",
                                         "creation manifests:", "-- ",
                                         "lint_pipeline_create_edges:"))]
    if not rows:
        raise Incomplete("cannot identify individual findings")
    return Counter(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", required=True, help="fetched PR base, e.g. origin/master")
    parser.add_argument("--pr", type=int, help="verify owner exception for exact PR head/base")
    args = parser.parse_args()
    if os.name != "posix":
        parser.error("run on Linux, WSL or macOS for process-group timeout support")
    try:
        return Runner().grade(Path.cwd(), args.base, args.pr)
    except (Incomplete, OSError, ValueError, KeyError) as error:
        print(f"short checks: incomplete: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
