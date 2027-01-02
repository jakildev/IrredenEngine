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
    "base-ratchets": (None, "include-layering", "include-weight", "duplicate-functions",
                      "instruction-refs", "cpp-portability", "creation-args-suite", "creation-args",
                      "creation-pipelines-suite", "creation-pipelines"),
    "dependency-pins": ("dependency-pins", "dependency-pins-suite"),
    "capture-evidence": ("capture-evidence",),
    "demo-presentation": (None, "demo-presentation-suite", "demo-presentation"),
    "header-checks": ("header-suite", "header-checks", None, "tick-singletons",
                      "cmake-ratchets", "pipeline-edges", "creation-manifests"),
    "python-lint": (None, "ruff", "state-mtime"),
    "rules-sweep": ("rules-sweep",),
    "shader-parity": (None, "shader-parity"),
    "glsl-front-end": (None, "glslang-version", "glsl-front-end", "glsl-control"),
    "format-check": (None, "format-suite", None, "format-check", "format-diff"),
}

# Full suites, builds, packaging, performance and GitHub state stay hosted.
HOSTED = {"auto-rereview", "baseline-edits-label", "editor-build", "engine-tests", "gcc-16",
          "linux-package", "lua-api-check", "perf-gate", "pr-closes-lint", "render-harness-tests",
          "shader-translation"}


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


# The annotation turns every failure into exit 1. The runner needs the check's
# own code: 2 is a tool error, not a finding.
ANNOTATION = re.compile(r' \|\| \{ echo "::error title=[^"\n]*"; exit 1; \}$')


def commands(text):
    """(command, tight) for the literal and single-line scalars in the indexed job."""
    setup, _, job = text.partition("\n    steps:\n")
    for step in re.split(r"^      - ", job, flags=re.M)[1:]:
        match = re.search(r"^        run: (.+)$", step, re.M)
        if not match:
            continue
        tight = "  RATCHET_TIGHT_BASE:" in setup or "  RATCHET_TIGHT_BASE:" in step
        value = match[1]
        if value == "|":
            body = re.match(r"(?:\n(?:          [^\n]*)?)+", step[match.end():])[0]
            value = textwrap.dedent(body).strip()
        if not value or value.startswith(">") or "${{" in value:
            if value.startswith('case "${{ github.event_name }}"'):
                yield None, tight  # Hosted format base resolution.
                continue
            raise ValueError(f"unsupported run step {value!r}")
        yield ANNOTATION.sub("", value), tight


def table(root: Path):
    workflows = root / ".github/workflows"
    fleet = (workflows / "fleet-tests.yml").read_text()
    covered = tuple(subjects.filter_paths(fleet))
    if not covered:
        raise ValueError("missing Fleet Tests covered filter")
    yield Check("fleet-fast", "bash scripts/fleet/tests/run_all.sh --tier fast", covered)
    yield Check("quiet-grep-pipes", "python3 scripts/fleet/lint_quiet_grep_pipes.py", covered)
    for workflow, names in STEPS.items():
        text = (workflows / f"{workflow}.yml").read_text()
        paths = tuple(subjects.paths_list(text, "pull_request"))
        steps = dict(zip(names, commands(text), strict=True))
        for name, (command, tight) in steps.items():
            if name is None or name == "format-diff":
                continue
            pin = ""
            if workflow == "format-check":
                pin = "clang-format"
                if name == "format-check":
                    command += "\n" + steps["format-diff"][0]
            elif name == "ruff":
                pin = "ruff"
            yield Check(name, command, paths, tight, pin)
