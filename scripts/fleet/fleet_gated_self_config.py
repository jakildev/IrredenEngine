"""The gated self-config path set: files no dispatched fleet role may edit.

One definition for every consumer that must agree on it (`fleet-state-scout`,
`fleet-plan-lint`). A dispatched worker's auto-mode gate refuses these edits
regardless of class; the owner, or a session the owner is driving, applies them.
"""

import fnmatch


def is_gated_self_config(path):
    return (
        fnmatch.fnmatch(path, ".claude/commands/role-*.md")
        or path.startswith(".claude/agents/")
        or (path.startswith(".claude/skills/") and path.endswith("/SKILL.md"))
    )
