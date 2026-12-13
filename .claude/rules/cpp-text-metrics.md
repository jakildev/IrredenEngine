---
paths:
  - "engine/**/*.{hpp,cpp,h,cc}"
  - "creations/**/*.{hpp,cpp,h,cc}"
---

> Sweep with `fleet-rules-sweep`, never `rg`/`Grep` rooted at `creations/`
> — see [`README.md`](README.md).

# Measure text through `IRPrefab::Text`, never a fixed glyph cell

Rule:

> **Never** compute a text extent from the lattice glyph cell outside the
> text module: no `glyphStepX(fontSize, size) * length`, no `kGlyphStepY`
> line arithmetic, no `IRRender::measureText`. Describe the run with an
> `IRPrefab::Text::TextSpec` and ask
> `engine/prefabs/irreden/render/text_metrics.hpp`.

The lattice sets are fixed-cell; a font with its own advances replaces them
behind `text_metrics.hpp` only if no caller multiplies a cell by a count.

## What to use instead

| Don't write | Write |
|-------------|-------|
| `s.size() * glyphMetrics(size).stepX_ * f` / `IRRender::measureText(s, wrap, size)` | `Text::measure(s, {size, f, wrap}).size_` |
| `glyphMetrics(size).height_ * f` (one line's height) | `Text::measure({}, spec).size_.y` |
| `glyphMetrics(size).stepY_ * f` / `kGlyphStepY` | `Text::lineHeight(spec)` |
| `((lines - 1) * stepY_ + height_) * f` (a block's height) | `Text::blockHeight(lines, spec)` |
| `i * glyphStepX(f, size)` (caret, column of byte `i`) | `Text::caretOffset(s, i, spec)` |
| `width / kGlyphStepX` (a field sized by character count) | `width / Text::advance(spec)` |

Widget code takes its spec from `Widget::detail::widgetTextSpec(themeText, size)`,
where `themeText` is the theme resolved once per tick
(`Widget::detail::resolveThemeText`); a native spec measures in the texels
that contain its device-pixel run.
Placement is not measurement: `IRRender::parityAlignedPosition` and the
`GuiText::queueGuiText` / `expandTextToCommands` layout stay where they are.

## Allowlist (do NOT flag these)

- The text module: `trixel_font*.hpp`, `trixel_text.hpp`,
  `gui_text_batch.hpp`, `text_metrics.hpp`.
- In-picture text drawn into a scene canvas: `canvas_draw.hpp`,
  `voxel_text.hpp`, `voxel_font.hpp`.
- `creations/editors/font_maker/**` — it edits the lattice sets themselves.
- `test/**` (outside this rule's `paths:`) — suites pin the legacy arithmetic.

## Detection

Exit **1** with non-zero coverage is a clean pass; dropping the negated
allowlist globs must turn it to exit **0** (the text module itself matches).

```
fleet-rules-sweep \
  --glob 'engine/**/*.{hpp,cpp,h,cc}' --glob 'creations/**/*.{hpp,cpp,h,cc}' \
  --glob '!engine/render/include/irreden/render/{trixel_font*,trixel_text,voxel_text,voxel_font}.hpp' \
  --glob '!engine/prefabs/irreden/render/{gui_text_batch,text_metrics,canvas_draw}.hpp' \
  --glob '!creations/editors/font_maker/**' \
  --pattern '^(?!\s*(//|\*)).*(\b(glyphMetrics|glyphWidth|glyphHeight|glyphStepX|glyphStepY|glyphSpacingX|glyphSpacingY|textRunWidth|textBounds|measureText|textBlockHeight|nextWordWidth)\s*\(|\bk(Small)?Glyph(Width|Height|SpacingX|SpacingY|StepX|StepY)\b)'
```

The pattern matches the helpers by bare name, so a local function that
reuses one of those names reads as a violation: rename it.

## Live deviations

**None.**
