# Check 2 — function-local `static` in system tick files

Part of [`simplify`](../SKILL.md) §2b. **Trigger:** the diff touches
`engine/system/**` or `system_*` files (prefab/creation system headers).

```
Grep tool with:
  pattern: '\bstatic\b(?!\s+constexpr)(?!\s+const\b)'
  glob:    '{engine/prefabs/irreden/**/system_*.{hpp,cpp},engine/system/**/*.{hpp,cpp},creations/**/system_*.{hpp,cpp}}'
  output_mode: 'content'
  -n: true
```

Keep only hits that are `+` lines in `git diff --unified=0`; pre-existing
hits belong to the live-deviation list and are noted, not re-flagged.

For each hit: move `static <T> name;` to a field on the `System<N>`
specialization, registered through `registerSystem`
([`.claude/rules/cpp-systems.md`](../../../rules/cpp-systems.md)
"Preferred: member-on-`System<N>` via `registerSystem`";
[`engine/system/CLAUDE.md`](../../../../engine/system/CLAUDE.md)).

Live deviations (note if touched): the register in
[`.claude/rules/cpp-systems.md`](../../../rules/cpp-systems.md) §"Live
deviations" is the only list.
