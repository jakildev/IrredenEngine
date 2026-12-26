---
paths:
  - "creations/**/*.cpp"
  - "creations/**/*.hpp"
---

# Creation pipelines use the shared composition helpers

Compose a creation's standard stages with `IRPrefab::Pipeline::voxelUpdate()`,
one of `worldRender()` or `unlitWorld()`, and `present()`. Do not hand-list a
stage that belongs to one of the `StageRow` tables in
`engine/prefabs/irreden/render/pipeline_suite_registry.hpp`; use a suite's
`StageOptions` when the creation needs a non-default member or omission.

Use `IRPrefab::Presentation` for the standard help, performance, and settings
chrome. Choose its `Options` explicitly when Escape does not open settings or
when the creation already owns the shared widget systems; keep
`TEXT_TO_TRIXEL` ahead of its render systems and the present suite after them.

A system whose per-entity tick does no work is a frame hook, not a
pseudo-system. Create it with `IRSystem::createFrameSystem` so the code states
that it runs once per frame without pretending to consume a component.

## Detection

`python3 scripts/lint_creation_pipelines.py` derives the suite-stage set from
the registry, scans tracked C++ files reported by `git ls-files creations`,
and fails on any raw suite-stage call or empty tick lambda. Every file's budget
is zero: no baseline entry admits a finding.

## Live deviations

None.
