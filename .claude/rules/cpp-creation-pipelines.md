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
and ratchets raw suite-stage calls and empty tick lambdas independently per
file. CI uses `--against` so inherited debt remains visible without failing an
unrelated change.

## Live deviations

Existing counts are recorded in
`scripts/lint_creation_pipelines_baseline.json`. Ordinary changes leave that
file untouched: the master-side ratchet job uses `--update-baseline` to shrink
it after debt disappears. A raise requires the owner override label.
