---
paths:
  - "engine/**/*.{cpp,hpp,tpp,h,mm}"
  - "creations/**/*.{cpp,hpp,tpp,h,mm}"
  - "tools/**/*.{cpp,hpp,tpp,h,mm}"
---

> Sweep with `fleet-rules-sweep`, never `rg`/`Grep` rooted at `creations/`
> — see [`README.md`](README.md).

# Environment reads go through IRUtility

Production engine and creation code reads environment variables through
`IRUtility` so each call site states its intended semantics:

- `envFlagSet(name)` for a non-empty boolean toggle. Values such as `"0"`
  are set and therefore true.
- `envString(name)` when unset and empty both map to an empty string.
- `envValue(name)` when absence must remain explicit or the exact value is
  parsed. It returns an owned value because later environment mutation can
  invalidate storage returned by `getenv`.

Do not call `std::getenv` directly outside `engine/utility`. Test helpers may
use platform environment APIs to set and restore variables. A standalone tool
that cannot link `IrredenEngineUtility` needs an explicit exemption glob in
the detector rather than a raw read being waved through.

## Detection

Exit **1** with non-zero coverage is a clean pass. `engine/ir_args.cpp` is an
explicit standalone exemption because it is compiled without the engine.

```
fleet-rules-sweep --pattern 'std::getenv\(' --glob '*.{cpp,hpp,tpp,h,mm}' --glob '!engine/utility/**' --glob '!test/**' --glob '!engine/ir_args.cpp' --glob '!**/third_party/**' engine creations tools
```

## Live deviations

**None.**
