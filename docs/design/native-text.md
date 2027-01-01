# Native screen text and the Irreden Mono font

Status: proposal. Nothing in the engine reads the font or the plan below yet;
the font generator, its rule suite and its specimen renderer are the only code
that exists.

GUI text today is drawn into the GUI trixel canvas with a hand-drawn lattice
font. That gives the engine its look, and it puts a hard floor under text
size: the smallest unit a glyph can be built from is one lattice triangle, four
device pixels wide on a 2x display. This document proposes a second text path
that draws real pixel fonts at device resolution above the GUI canvas, a font
designed for it, and the loader that lets a creation use any open bitmap or
outline font the same way. The lattice font stays for text that belongs in the
picture.

![Current trixel text beside Irreden Mono in the same pixel area](assets/native-text/comparison.png)

Every panel above is 500x350 device pixels at 1:1. The left column is cropped
from the committed `shape_debug` reference (`text_size_sample.png`).

## What the current path costs

| | Cell in GUI texels | Cell on a 2x display | Characters across 500 px | Character set |
|---|---|---|---|---|
| Trixel `LARGE`, `fontSize` 1 | 8 x 14 | 32 x 28 px | 15 | 63, uppercase only |
| Trixel `SMALL`, `fontSize` 1 | 6 x 10 | 24 x 20 px | 20 | 63, uppercase only |
| Irreden Mono 14 | n/a | 12 x 24 px | 41 | 106, mixed case |
| Irreden Mono 8 at 1x | n/a | 6 x 12 px | 83 | 106, mixed case |

- A GUI texel covers 2x1 framebuffer pixels and displays as a lattice triangle
  ([GUI trixel display](gui-trixel-display.md)). A glyph stroke cannot be
  thinner than that triangle, and a horizontal 1-row stroke is a chain of
  diamonds, so the `SMALL` set spends 24x20 device pixels per cell and still
  reads worse than a 6x12 pixel font.
- Both sets are fixed cells indexed by ASCII byte. Lowercase draws the
  uppercase glyph. There is no UTF-8, no per-glyph advance, and no way to load
  a font from a file.
- Text extents are computed as `glyphStepX(fontSize, size) * length`. About
  170 references to `TextSize` and the fixed-cell metric helpers are spread
  over the widget, layout, Lua and editor code, and none of them can measure
  a run in a font whose cell they do not know.

## Research

Sources are numbered in [Sources](#sources).

### Rendering technique

- **Small UI text is drawn from per-size coverage bitmaps everywhere it
  matters.** Dear ImGui, Godot, Unreal Slate, Unity's raster modes and Zed all
  rasterize each glyph at the device pixel size into an alpha atlas and draw
  textured quads [4][5][6][10][22]. None of them use a distance field for body
  text by default.
- **Distance fields lose at small sizes.** msdfgen needs its screen pixel range
  to stay at or above 1 and warns below 2 [12]; Godot's docs say MSDF is less
  clear at small sizes because it cannot hint [10]. A 12 px glyph from a 32 px
  field sits under that limit.
- **Direct-curve GPU text does not hint either.** Slug's patent was dedicated
  to the public domain in March 2026 and its reference shaders are MIT [16].
  That makes it the candidate for zoomable or world-space text later; it does
  not help 7 to 16 px labels.
- **Outline rasterizers differ on exactly the sizes we care about.**
  `stb_truetype` is unhinted with box-filter coverage; ImGui's own docs call it
  "not ideal" for small sizes and recommend FreeType's light hinting [4][8].
  `stb_truetype.h` 1.26 and `stb_rect_pack.h` are already in the tree through
  `cmake/ir_fetch_stb.cmake`, reads TrueType and CFF outlines, and is not safe
  on untrusted files [1].
- **Nothing rasterized from an outline matches a strike drawn for the size.**
  Every well-regarded small bitmap family (Terminus, Spleen, Dina, Gohufont)
  hand-draws each size, uses integer doubling only for HiDPI, and keeps 1 px
  stems up to a cap height of about 10 to 12.
- **Placement rules.** Snap the baseline and, for bitmap or hinted glyphs, the
  x origin to whole device pixels; draw pixel fonts at whole-number multiples
  with nearest sampling; skip LCD subpixel rendering [3][10][36][37].
- **Atlas rules.** R8, grown on demand, with each key fixed to one region while
  it is live. Space is reused only after explicit whole-strike eviction, while
  no queued instance or retained pointer refers to that strike. Upload ordering
  against encoded draws belongs to the backend (Metal resource ownership and
  OpenGL command order) [6][40].

### Legibility

- Reading speed is flat above about 0.2 degrees of x-height and falls quickly
  below it [72]. At 60 cm that is roughly 8 physical pixels on a 96 ppi
  monitor. A 5 or 6 px x-height at 1x is a glance-label size, which is an
  argument for whole-number UI scaling being a first-class setting.
- Square, closed letterforms degrade faster than open ones as size drops: in
  one comparison a square grotesque's threshold rose 62% where a humanist
  face's rose 26% [77]. A chamfered design has to keep apertures open.
- Within one typeface, a slab on `i`, a tail on `l`, wider `j`/`l`/`t`, and a
  double-storey `a` each measurably reduce misreads [74].
- Near the size limit a fixed-width face reads better than a proportional one;
  at comfortable sizes proportional is about 5% faster [78].
- Light text on a dark ground is harder than the reverse at threshold [77], so
  a dark editor theme should not use the thinnest strike for body text.

### Open fonts worth loading

Licence details and the full survey are in the sources; the short list:

| Font | Licence | Why |
|---|---|---|
| Spleen | BSD 2-Clause, no naming restriction | Six hand-drawn BDF sizes from 5x8 to 32x64, box drawing and Latin-1 [S-Spleen] |
| Terminus | OFL 1.1, Reserved Font Name | Nine sizes with real bold; must not be presented under its own name once converted [S-Terminus] |
| Cozette | MIT | 6x13 with very wide symbol coverage, a good fallback [S-Cozette] |
| Departure Mono | OFL 1.1, no reserved name | The closest existing face to this brief; outline, valid at multiples of 11 px [S-Departure] |
| JetBrains Mono | OFL 1.1, no reserved name | Scalable fallback with a tall x-height [S-JetBrains] |
| Tektur, Oxanium, Kode Mono | OFL 1.1 | The chamfered references the custom design was checked against |

Converting an OFL font to an atlas is most safely treated as a Modified
Version: commit the upstream file and its licence unmodified, bake at load or
build time, ship the licence with the creation, and do not show a reserved name
in a font picker [83].

## Irreden Mono

A monospaced 1-bit pixel font generated from one parametric source.

![The eight strikes at 1:1](assets/native-text/ladder.png)

### Construction rules

1. **Strokes are whole pixels.** Every stem and bar is an axis-aligned
   rectangle `stem` pixels thick. No size is a resample of another.
2. **Three slopes only.** Every edge that is not horizontal or vertical is
   1:2 (two rows per column), 1:1, or 2:1. Those are the slopes that step
   evenly on a pixel grid, and 2:1 is the edge of every trixel on screen. A
   diagonal that cannot span its box at one of them runs at that slope for as
   far as it can and finishes as a straight stem, which is how `V`, `M`, `N`,
   `W`, `7` and `Y` are built.
3. **Chamfers, not curves.** Round letters are rectangles with 1:2 corner
   cuts. The cut scales with the strike and the inner corner is filled so the
   diagonal keeps the stem's thickness.
4. **Apertures stay open.** A terminal is drawn only when at least `stem` rows
   of opening remain, and `6` and `9` have none, so `c`, `e`, `s`, `C` and `G`
   never close up in the dense strikes.
5. **Confusable pairs differ by structure.** Slashed `0`; `I` with full
   serifs, `l` with a flag and a right tail, `1` with a diagonal flag and a
   base; `5` with a flat top and a raised bar against `S`; double-storey `a`;
   `i` and `j` with a top slab.

![Small strikes at 2x zoom](assets/native-text/specimen-small-2x.png)
![Large strikes at 1:1](assets/native-text/specimen-large.png)

### Strikes

| Strike | Cell (advance x line) | Cap / x-height / descender | Stem | Use |
|---|---|---|---|---|
| 7 | 6 x 11 | 7 / 5 / 2 | 1 | Densest readout: tables, status lines |
| 8 | 6 x 12 | 8 / 6 / 2 | 1 | Default small UI text at 1x |
| 10 | 8 x 16 | 10 / 7 / 3 | 1 | Body text at 1x |
| 10b | 10 x 16 | 10 / 8 / 3 | 2 | Bold at the 16 px line |
| 12 | 10 x 20 | 12 / 9 / 3 | 1 | Light large text |
| 14 | 12 x 24 | 14 / 10 / 4 | 2 | Default UI text at 2x |
| 21 | 18 x 36 | 21 / 15 / 6 | 3 | Headings, 3x |
| 28 | 24 x 48 | 28 / 20 / 8 | 4 | Titles, 4x |

The cap-8 / x-6 strike in a 6x12 cell is the same split Terminus 6x12, Spleen
6x12 and Cozette use. Strikes 14, 21 and 28 share the 7 strike's proportions at
2x, 3x and 4x, with real diagonals where pixel doubling would show stairs.

Coverage is printable ASCII plus eleven UI symbols (arrows, the two disclosure
triangles, check, multiply, bullet, ellipsis, degree): 106 glyphs per strike.

![Glyph sheet, strike 8 at 6x](assets/native-text/glyphs-8-6x.png)
![Glyph sheet, strike 14 at 3x](assets/native-text/glyphs-14-3x.png)

### Source and tooling

- [`scripts/irreden_mono.py`](../../scripts/irreden_mono.py) holds the masters
  and one short program per glyph. `--bdf <dir>` writes every strike as BDF
  2.1; `--master 8 --chars "aG5"` prints glyphs as text rows; `--diff <dir>` lists the
  glyphs in a directory of committed strikes that no longer match what the
  generator draws.
- [`scripts/irreden-mono-specimen.py`](../../scripts/irreden-mono-specimen.py)
  renders the images in this document. It is stdlib-only.
- [`scripts/tests/test_irreden_mono.py`](../../scripts/tests/test_irreden_mono.py)
  runs the rules over every strike: one distinct glyph per character, every
  glyph inside its cell through a BDF write and re-parse, body and stem parity,
  mirror symmetry of the symmetric letters, and a pixel-distance floor on the
  confusable pairs (`O0`, `Il`, `l1`, `I1`, `5S` and twelve more).
- A new size is a new `Master` line. Body width and stem must have the same
  parity so centred stems land on pixels.

### Known gaps

- `@` and `&` are constructed, not drawn, and are weak in strike 10b.
- Strikes 10 and 12 are thin for body text on a dark theme; a 2 px-stem
  strike at the 20 px line is the obvious addition.
- No Latin-1, box drawing, bold beyond 10b, or italic. No proportional cut.
- The rule suite checks structure, not taste. Letterforms have been reviewed
  by eye on the sheets above and in no running UI.

## Engine design

### Scope

| Text | Path |
|---|---|
| GUI and overlay text (widgets, free text entities, perf HUD, help overlay, settings menu, actions window) | Native screen text, opt-in per style, then the default |
| Text inside the picture (`IRPrefab::CanvasDraw` on a named canvas, voxel text) | Unchanged: the lattice font and `c_text_to_trixel` |

Widget chrome (fills, borders, sliders) stays on the GUI trixel canvas. Only
glyphs move.

### Font data

A **font** is a set of strikes. A **strike** is one pixel size: line metrics, a
codepoint map, and for each glyph a bitmap (1-bit or 8-bit coverage), an
advance and a bearing. Two sources produce strikes:

- **Bitmap fonts** load from BDF. The format is line-oriented text, carries
  exactly the fields a strike needs, and is what Spleen, Terminus, Cozette,
  Tamzen and Unifont publish. Irreden Mono ships as generated BDF strikes under
  `engine/data/fonts/irreden_mono/`, staged by `irreden_bundle_assets`.
- **Outline fonts** (TTF, OTF) rasterize through `stb_truetype` on first use
  of a size, into the same strike structure. No new dependency. FreeType is a
  later, optional backend if hinted small outline text turns out to matter;
  the strike interface does not change.

Decoding lives beside `engine/render/src/image_data.cpp`, which already owns
the stb build. Strings are decoded as UTF-8; a codepoint missing from a font
falls through a per-font fallback list and then to a drawn box.

### Glyph cache

One R8 atlas page (1024x1024 to start), shelf-packed and keyed by (font,
strike, codepoint). A strike is uploaded whole the first time a spec resolves
to it, including fallback strikes and their missing-glyph boxes, before any
widget queues text. Queueing only reads regions already present. A key's
region is fixed while the key is live; a full page adds a page rather than
evicting anything. `IRPrefab::Text::replaceFont` is the only eviction caller,
and it may evict a strike only while no queued instance samples it directly or
through a fallback chain and no caller retains a pointer or resolved spec from
it. `FontId` is the only stable font handle; strike, glyph, atlas-region, and
resolved-face pointers are tick-local. Reused space is uploaded in backend
command order; filtered sampling would additionally require clearing a reused
slot. `TextureFormat` has no single-channel normalized format today, so `R8`
is added to both backends.

### Drawing

Text is drawn on the default framebuffer after `GUI_CANVAS_TO_SCREEN`, as one
ordered list of instanced quads:

- A **glyph** instance samples the atlas with nearest filtering at an integer
  device-pixel origin and blends coverage times colour.
- A **cover** instance redraws the GUI canvas over a rectangle, using the same
  lattice sampling the composite uses.

Covers are what keep painter's order. Today a dropdown strip hides the labels
under it because it paints later into the same canvas. With glyphs on a later
pass, an opaque fill that is queued after a text run and overlaps it queues a
cover, and the cover is drawn between that run and the strip's own text. A
cover that overlaps no earlier run is dropped on the CPU, so a static panel
layout queues none. This needs no extra render target and no depth buffer.

Translucent fills cannot use a cover (the canvas would be applied twice). A
translucent fill instead erases what is queued under it on the CPU
(`Text::eraseUnder`): an instance inside the rectangle is removed and one the
rectangle crosses is cut on its own pixel grid, covers included, so the fill
hides native text as it hides lattice text. `Text::hideUnder` picks between
the two by the fill's alpha; the widget painter's `fillOpaque` and the
standard chrome panels (help overlay, perf HUD, hover help) go through it. A
fill that should leave earlier text showing, such as the dock drop preview,
stays a plain `IRRender::fillRect`.

On Metal the pass binds its instance buffer through the glyph command slot the
text system already owns, since indices 0 to 30 are taken.

When the GUI composites through the game framebuffer (`gui_pixelated`, or no
`GUI_CANVAS_TO_SCREEN`), `SCREEN_TEXT_TO_FRAMEBUFFER` draws the same list into
the main framebuffer in game pixels at text scale 1, after the framebuffer
producers (`TRIXEL_TO_FRAMEBUFFER`, `IMAGE_TO_FRAMEBUFFER`) and before the
framebuffer overlays, so the text upscales with the GUI. Covers sample the GUI
canvas at the gather's texel footprint. `Text::latchRoute` picks the route,
the text scale and the texel geometry once per frame, at the frame boundary;
a route whose pass is not registered draws the lattice font.

### Units and scale

- Widget layout keeps GUI texels. `guiTrixelToScreenPx` already maps them to
  device pixels.
- A text run is measured and placed in device pixels and reported to layout as
  the texel rectangle that contains it. Centring is done in pixels, so a label
  no longer shifts by a texel to keep lattice parity.
- A style names a font and a size in pixels at 1x. The **text scale** is a
  whole number: `gui_text_scale` (or the settings menu's `TEXT SCALE` row)
  when it is above 0, else the display's content scale rounded, at least 1. It
  is latched at a frame boundary, so layout and raster never disagree within a
  frame. The pixelated route draws at scale 1.
- **One device size per run:** `target = sizePx * textScale`. Every font in
  the run's fallback chain is selected at that size.
- **Selection.** A family with an outline source uses its strike at `target`
  (a listed bitmap strike of exactly that size, else one rasterized at it) at
  factor 1. A bitmap-only family uses the strike S and whole factor k of the
  requested weight with `S * k <= target` that maximize the product, then S:
  Irreden Mono 12 at scale 2 is the 24 strike, 16 at scale 2 is the 16 strike
  replicated by 2. A family with no strike at or below `target` contributes no
  entry.
- **Sizes a strike draws.** For a bitmap-only family, only a size whose
  `target` is itself a regular strike draws at factor 1.
  `Text::strikeSizes(fonts, font, textScale)` lists those sizes (Irreden Mono:
  11, 12, 16, 20, 24, 36, 48 at scale 1 and 6, 8, 10, 12, 18, 24 at scale 2),
  and `Text::stepSize` moves a size to its neighbour in the list
  (`text_size_steps.hpp`). `Text::textScale()` is the scale as it stands for a
  caller outside a frame; it reads the composite route registered at the
  call. A control that changes the size of text steps along this list, so it
  never lands on a replicated strike.
- **Text size setting.** `Text::registerTextSizeSetting()` (Lua
  `IRText.registerSizeSetting()`) adds a `TEXT SIZE` row to the settings menu
  and sets the widget theme's `snapSizeToStrikes_`. The row lists the default
  font's `strikeSizes` at the text scale, so its list changes with
  `TEXT SCALE`. The theme's `sizePx_` stays the size that was asked for;
  default text draws at `Text::drawnSizePx`, the listed size nearest it, the
  smaller of two equally near. Irreden Mono asked for 20 draws 18 at scale 2
  and 20 again at scale 1. A creation opts in; the row lists nothing while the
  default is the lattice sets or a family with an outline source. The choice
  lasts for the run, like the text scale.
- **Chain order** is unchanged: the font's own entry, then each fallback's in
  manifest order. A codepoint draws from the first entry that has it; one no
  entry has draws the first entry's box.
- **Geometry.** A glyph's bitmap, bearings and advance are multiplied by its
  entry's factor. The run's ascent and line height are the first entry's,
  times its factor, and a fallback glyph sits on that baseline by its own
  scaled bearing. Measuring applies the same factors as drawing, and the atlas
  holds each strike once at its own size: the factor exists only at draw
  time.

### API shape

```cpp
// engine/prefabs/irreden/render/text.hpp
namespace IRPrefab::Text {
FontId loadFont(std::string_view path);          // .bdf, .ttf, .otf, or a family manifest
FontId builtinFont();                            // Irreden Mono
void setDefault(FontId font, int sizePx);        // the widget font; a Lua spec's absent keys
TextExtent measure(std::string_view utf8, const TextSpec &spec);
int caretOffset(std::string_view utf8, std::size_t byteIndex, const TextSpec &spec);
}
```

```lua
local mono = IRText.loadFont("data/fonts/spleen/spleen.irfont")
IRText.setDefault(IRText.builtin(), 12)
IRGui.makeLabel(x, y, "Half extents", color, { font = mono, size = 16 })
```

```lua
-- "Text larger": the next size the default font draws from a strike of its own.
local larger = IRText.stepSize(sizePx, 1)      -- IRText.strikeSizes() is the list
IRText.setDefault(IRText.builtin(), larger)
```

- `C_TextStyle` gains `font_` and `sizePx_`. A style with no font keeps the
  lattice path, so existing creations and saves are unchanged.
- `C_WidgetTheme` gains the same pair as the widget default. Each
  text-bearing widget component (panel title, label, button, slider, checkbox,
  list, dropdown, and number field) carries its own `WidgetFont`, which a Lua font
  spec fills and which draws over the theme's while the widget draws natively.
  The builder that sets it records the face (`Text::prepareFace`), which keeps
  only `(FontId, sizePx)`. Before the per-entity ticks, the widget
  `beginTick` (`resolveThemeText`) binds every recorded face the way
  `Text::resolve` binds the theme (`Text::resolvePreparedFaces`: its fallback
  chain, every strike in it resident) into a table that is readable only
  until the next queue reset, `addFont` or `replaceFont`. The whole table binds once per
  queue serial; the other widget systems' `beginTick` calls in that frame
  bind only faces prepared since. The per-widget lookup
  (`Text::preparedSpec`) is one hash lookup returning a pointer into that
  table; it never resolves, rasterizes, grows the face table, allocates or
  uploads. The widget layout helpers and `WidgetText::TextRun` borrow that
  spec (or the theme's) rather than copy it, because a native spec owns its
  fallback chain. A face nothing
  prepared (a widget restored from a save) draws the theme's spec for one tick
  and is noted in a fixed-size request list; the next prepass prepares it.
- A non-regular bitmap strike is drawn by loading its BDF as its own font and
  naming that font and pixel size in the widget's font spec.
- Config keys: `gui_font` (empty = lattice, `builtin` = Irreden Mono, else a
  font file path relative to the run directory), `gui_font_size`,
  `gui_text_scale` (0 = follow the display).
- The font registry is a singleton component; nothing is added to
  `IRRender::` or `RenderManager`.

## Plan

Each step is one PR-sized change with the validator that proves it. The
committed BDF strikes are the font's source of truth: the generator produces a
strike, and from then on the file is edited like any other font, in
`IRFontMaker` or by hand.

1. **Font strikes in the tree.** The generator, its rule suite, this document,
   the eight BDF strikes and the family manifest under
   `engine/data/fonts/irreden_mono/`. The rule suite runs over the committed
   strikes, and the generator reports where a committed strike differs from
   what it would generate instead of overwriting it.
   Validator: `python3 scripts/tests/test_irreden_mono.py`.
2. **Text measurement seam.** `IRPrefab::Text::measure` / `caretOffset` over
   the two lattice sets, with every widget, layout-audit, Lua and editor call
   site moved onto them. No pixel changes.
   Validator: `render-verify --all` byte-identical; a path-scoped rule whose
   `fleet-rules-sweep` detection fails on fixed-cell arithmetic outside the
   text module.
3. **Font data and atlas.** UTF-8 decode, BDF loader, strike and family
   structures, the `.irfont` manifest, shelf packer, `TextureFormat::R8` on
   OpenGL and Metal.
   Validator: headless gtests over the committed strikes and a malformed BDF
   corpus.
4. **Screen text pass.** The ordered instance list, glyph and cover shaders
   for both backends, `C_TextStyle::font_`, free-text entities, and a
   `--native-text-sample` shot in `shape_debug`.
   Validator: a pixel-exact metric that rasterizes the same strings from the
   BDF in Python and requires the captured region to match it exactly (1-bit
   strikes at integer origins leave no tolerance to argue about).
5. **Widgets.** Theme font, pixel-space placement in `widget_text_layout.hpp`,
   covers for overlapping fills, caret and selection in text and number
   fields, the layout audit.
   Validator: `gui-verify` rows for caret position, an open dropdown over
   labelled widgets, and a hidden widget; a widget-sample reference.
6. **Lua and config.** `IRText.loadFont` / `setDefault` / `measure`, style
   table fields, `gui_font` and `gui_font_size`.
   Validator: Lua binding gtests; a `default` demo shot.
7. **Outline fonts.** `stb_truetype` strikes, fallback chains, the missing
   glyph box.
   Validator: gtests over a committed open-licence fixture font; a shot mixing
   a bitmap font with an outline fallback.
8. **Text scale.** Content-scale strike selection, `gui_text_scale` and its
   settings-menu entry, native text in the `gui_pixelated` composite.
   Validator: a strike-selection gtest table; references at text scale 1, 2
   and 3; the GUI routing gtest gains the native-text arm.
9. **Font editor.** `IRFontMaker` opens a BDF strike or an `.irfont` family,
   edits glyphs on a square-pixel grid sized to the strike, adds a glyph for a
   new codepoint, previews unsaved edits through the screen text pass, and
   saves a glyph back into its BDF in place.
   Validator: `gui-verify IRFontMaker` table and edit rows for a BDF strike; a
   save round-trip gtest on temporary copies.
10. **Voxel editor adoption.** The editor's theme moves to Irreden Mono and
    its panels re-fit; its references are re-blessed.
11. **Font maker, launcher and overlay adoption.** The same for the font
    maker, the launcher, the perf HUD, the help overlay, the settings menu and
    the actions window.

Steps 1 and 2 start together. Step 3 follows 1, and 4 follows 3. Steps 5, 7
and 9 follow 4 (5 also needs 2). Step 6 follows 5, step 8 follows 6 and 7,
step 10 follows 8, and step 11 follows 9 and 10.

### Decisions

Recorded 2026-11-29, when the owner approved the proposal as written.

1. **The look** is approved as drawn: 1:2 chamfers, slashed zero, squarish
   `2` / `3` / `5`. Glyphs stay editable, so this is a starting point.
2. **Outline rasterizer:** `stb_truetype`, no new dependency. FreeType stays a
   possible later backend behind the same strike interface.
3. **Bundled third-party fonts:** none ship in `engine/data` in this epic. An
   open-licence font is committed as a test fixture only.
4. **Licence:** Irreden Mono is covered by the repository's MIT licence.
5. **Default:** the lattice font stays the engine default. Creations opt in
   one at a time (steps 10 and 11); flipping the engine default is a separate
   decision after them.

### Not in this plan

- Distance-field or direct-curve text for zoomable and world-space labels.
- Shaping, bidirectional text, ligatures, kerning.
- A proportional cut, italics, and weights beyond the strikes listed.
- Editing glyph metrics (advance, bearing) or outline fonts in `IRFontMaker`.

## Sources

- [1] stb_truetype.h: https://raw.githubusercontent.com/nothings/stb/master/stb_truetype.h
- [3] stb oversampling notes: https://github.com/nothings/stb/blob/master/tests/oversample/README.md
- [4] Dear ImGui FONTS.md: https://github.com/ocornut/imgui/blob/master/docs/FONTS.md
- [5] Dear ImGui 1.92.0 release notes: https://github.com/ocornut/imgui/releases/tag/v1.92.0
- [6] Dear ImGui BACKENDS.md: https://github.com/ocornut/imgui/blob/master/docs/BACKENDS.md
- [8] FreeType on text rendering: https://freetype.org/freetype2/docs/hinting/text-rendering-general.html
- [10] Godot, using fonts: https://docs.godotengine.org/en/stable/tutorials/ui/gui_using_fonts.html
- [12] msdfgen: https://github.com/Chlumsky/msdfgen
- [16] A decade of Slug: https://terathon.com/blog/decade-slug.html
- [22] Zed, rendering at 120 fps: https://zed.dev/blog/videogame
- [36] Text rendering hates you: https://faultlore.com/blah/text-hates-you/
- [37] GTK on fractional scales and hinting: https://blog.gtk.org/2024/03/07/on-fractional-scales-fonts-and-hinting/
- [40] Metal `replaceRegion`: https://developer.apple.com/documentation/metal/mtltexture/replace(region:mipmaplevel:slice:withbytes:bytesperrow:bytesperimage:)
- [72] Legge and Bigelow 2011: https://pmc.ncbi.nlm.nih.gov/articles/PMC3428264/
- [74] Beier and Larson 2010: https://www.microsoft.com/en-us/research/uploads/prod/2021/06/Beier-Larson-2010-Design-Improvements-for-Frequently-Misrecognized-Letters.pdf
- [77] Dobres et al. 2016: https://pmc.ncbi.nlm.nih.gov/articles/PMC5213401
- [78] Mansfield, Legge and Bane 1996: https://legge.dl8.umn.edu/sites/legge.psych.umn.edu/files/files/media/mansfield96_psychophysics_of_reading_xv-_font_effects_in_normal_and_low_vision.pdf
- [83] OFL FAQ: https://openfontlicense.org/ofl-faq/
- [S-Spleen] https://github.com/fcambus/spleen
- [S-Terminus] https://terminus-font.sourceforge.net/
- [S-Cozette] https://github.com/slavfox/Cozette
- [S-Departure] https://github.com/rektdeckard/departure-mono
- [S-JetBrains] https://github.com/JetBrains/JetBrainsMono
- Tektur: https://github.com/hyvyys/Tektur · Oxanium: https://github.com/sevmeyer/oxanium · Kode Mono: https://github.com/isaozler/kode-mono
