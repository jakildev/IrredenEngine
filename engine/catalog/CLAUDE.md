# engine/catalog/ — read-only creation and asset discovery

The catalog is a setup-time filesystem service. It depends only on `asset/`,
`utility/`, and `common/`; keep ECS, rendering, world, and prefab runtime
dependencies out.

All caller paths are relative to the service's trusted tool root and pass
through `IRUtility::resolveContainedPath` before any read. Returned paths are
also tool-root-relative so Lua can pass them directly to other contained-path
services.

Beside each built executable the scan reads two build-tree records, the
ir-run verdict and the `<target>.irargs.json` launch descriptor
(`launch_descriptor.hpp`). It trusts one only when it validates in full and,
for the descriptor, is no older than the executable; otherwise it is
discarded, never repaired.

The scan never follows symlinks or descends into `.git`, `.claude`,
`node_modules`, or a directory whose name starts with `build`.

`roots()` and `scanRoots(ids)` are the worktree-root surface: ids, never
paths, checked by `IRUtility::resolveWorktreeRoot`. Each root scans against
its own `<root>/build` and resolves its manifest docs inside itself, while
every returned path stays tool-root-relative; `Creation::root_` is the id.

`inventory(root, dir)` lists one creation's files up to a nested `creation.json`
or `.git` plus its `docs` / `shared` links; bad links are issues, never throws.
