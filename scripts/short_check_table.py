"""The PR workflows are the executable table. Index their run steps for local use.

Each tuple names the run steps in workflow order. None is hosted setup
(installation, fetch or event resolution). The contract suite locks the
commands, selection and environment independently of this index.
"""
import re
import textwrap
from dataclasses import dataclass
from pathlib import Path

from fleet import fleet_test_subjects as subjects

# Keep the writing check last. Its final diff belongs to the same verdict.
STEPS = {
    "whitespace": ("whitespace", "workflow-contract"),
    "no-plan-files": ("plan-files", "pr-screenshots"),
    "comment-refs": (None, "comment-refs"),
    "home-paths": ("home-paths",),
    "instruction-size": (None, "instruction-size"),
    "instruction-refs": (None, "instruction-refs"),
    "duplicate-functions": (None, "duplicate-functions"),
    "dependency-pins": ("dependency-pins", "dependency-pins-suite"),
    "capture-evidence": ("capture-evidence",),
    "cpp-portability": (None, "cpp-portability"),
    "creation-pipelines": (None, "creation-pipelines-suite", "creation-pipelines"),
    "creation-size": (None, "creation-size-suite", "creation-size"),
    "demo-presentation": (None, "demo-presentation-suite", "demo-presentation"),
    "include-layering": (None, "include-layering"),
    "header-checks": ("header-suite", "header-checks", None, "tick-singletons",
                      "cmake-ratchets", "pipeline-edges", "creation-manifests"),
    "python-lint": (None, "ruff", "state-mtime"),
    "rules-sweep": ("rules-sweep",),
    "shader-parity": (None, "shader-parity"),
    "glsl-front-end": (None, "glslang-version", "glsl-front-end", "glsl-control"),
    "format-check": (None, "format-suite", None, "format-check", "format-diff"),
}

# Full suites, builds, packaging, performance and GitHub state stay hosted.
HOSTED = {"auto-rereview", "baseline-edits-label", "editor-build", "engine-tests",
          "linux-package", "lua-api-check", "perf-gate", "pr-closes-lint", "render-harness-tests"}


@dataclass(frozen=True)
class Check:
    name: str
    command: str
    paths: tuple = ()
    tight: bool = False
    pin: str = ""

    def selected(self, changed):
        return not self.paths or any(
            subjects.filter_entry_matches(pattern, path)
            for pattern in self.paths for path in changed
        )

    @property
    def relative(self):
        # Shader parity also enforces flat rules on every tree.
        if self.name == "shader-parity":
            return False
        return self.name in {"whitespace", "format-check"} or any(
            token in self.command for token in ("$AGAINST_ARGS", "$RATCHET_ARGS", "--against ")
        )


def commands(text):
    """Only the literal and single-line scalars in the indexed jobs."""
    for match in re.finditer(r"^        run: (.+)$", text, re.M):
        value = match[1]
        if value == "|":
            body = re.match(r"(?:\n(?:          [^\n]*)?)+", text[match.end():])[0]
            value = textwrap.dedent(body).strip()
        if not value or value.startswith(">") or "${{" in value:
            if value.startswith('case "${{ github.event_name }}"'):
                yield None  # Hosted format base resolution.
                continue
            raise ValueError(f"unsupported run step {value!r}")
        yield value


def table(root: Path):
    workflows = root / ".github/workflows"
    fleet = (workflows / "fleet-tests.yml").read_text()
    covered = subjects.filter_paths(fleet)
    if not covered:
        raise ValueError("missing Fleet Tests covered filter")
    yield Check("fleet-fast", "bash scripts/fleet/tests/run_all.sh --tier fast", tuple(covered))
    for workflow, names in STEPS.items():
        text = (workflows / f"{workflow}.yml").read_text()
        paths = tuple(subjects.paths_list(text, "pull_request"))
        tight = "  RATCHET_TIGHT_BASE:" in text
        steps = dict(zip(names, commands(text), strict=True))
        for name, command in steps.items():
            if name is None or name == "format-diff":
                continue
            pin = ""
            if workflow == "format-check":
                pin = "clang-format"
                if name == "format-check":
                    command += "\n" + steps["format-diff"]
            elif name == "ruff":
                pin = "ruff"
            yield Check(name, command, paths, tight, pin)
