# IRFontMaker

Draws and edits the GUI canvas's trixel-font glyphs on their lattice, then
writes an edited glyph back into its header's bitmap literal in place. It
edits the native text strikes too: a BDF strike's glyphs on a square-pixel
grid, saved back into the `.bdf` in place. The lattice display geometry and
authoring rules are in
[`docs/design/gui-trixel-display.md`](../../../docs/design/gui-trixel-display.md);
the native text font and its strikes in
[`docs/design/native-text.md`](../../../docs/design/native-text.md).

## Launch

```bash
fleet-build --target IRFontMaker
fleet-run IRFontMaker
fleet-run IRFontMaker --font-header path/to/my_font.hpp
fleet-run IRFontMaker --font path/to/strike.bdf
fleet-run IRFontMaker --font path/to/family.irfont
```

Without `--font-header` the editor opens the shipped LARGE
(`engine/render/include/irreden/render/trixel_font.hpp`) and SMALL
(`trixel_font_small.hpp`) sets and starts on LARGE. `--font-header` opens any
header that follows the shipped schema: `k<P>GlyphWidth` / `Height` /
`SpacingX` / `SpacingY` constants, `k<P>Glyph_<Name> = make<P>Glyph("row"
...)` literals, and a `get<P>Glyph(char c)` switch. The prefix picks the
slot and rule set: `Small` is the SMALL slot, any other prefix the LARGE slot
(a 4-wide cell with another prefix checks against the SMALL rules). The
header is labelled CUSTOM. A header the editor cannot parse shows its error
and cannot be saved. A new set opened this way is edited and saved like the
shipped ones; adding it to `IRRender::TextSize` is separate engine work.

The picker also lists every strike of the committed Irreden Mono family
(`engine/data/fonts/irreden_mono/irreden_mono.irfont`, in the source tree,
not the staged copy), labelled `MONO <cell>`. `--font` opens one more `.bdf`
strike, or every strike an `.irfont` family lists, labelled `FONT <cell>`,
and starts on it. A strike the engine's BDF loader refuses shows its error
and cannot be saved.

## Screen

- **Character table.** One cell per character the engine draws with its own
  glyph (63: A-Z, 0-9, punctuation, space), each showing its working
  bitmap. Lowercase letters draw the uppercase glyph and are listed as ALSO
  on the info line, not as cells. Blue is an empty bitmap (Space is empty by
  design), red a character the header's switch has no case for, orange a
  literal with the wrong row count or width. A red bar under a cell means a
  rule finding; a green mark means unsaved edits.
- **Edit grid.** The selected glyph magnified with the lattice scaling text
  uses (`c_text_to_trixel`): each texel is its left- or right-pointing
  triangle, with unlit texels shaded by orientation so the parity is visible.
  Texels a rule flags are red, and the info line names the rule and cell:
  `lone triangle`, `wrong parity` (a notched stem end in LARGE, an odd-row
  outer texel in SMALL), and `SAME AS <char>` for a bitmap another character
  already uses.
- **Sample strip.** The text-input string drawn with the working bitmaps of
  both sets at font size 1 and 2, LARGE in white and SMALL in blue, so an edit
  shows in context before it is saved.

With a BDF strike picked:

- **Character table.** One cell per glyph the strike has, in codepoint order,
  each a thumbnail of its working bitmap (a cell wider than 12 pixels draws
  one thumbnail pixel per 2 or 3). The wheel scrolls it when the glyphs do not
  fit. Blue is a glyph with no lit pixel, orange a block the editor cannot
  rewrite; a red bar marks a finding, a green mark unsaved edits.
- **Edit grid.** Square pixels over the strike's cell, the advance by the
  line height, grown to any bitmap pixel outside it. The cap-height and
  x-height rows are shaded as guides; pixels outside the glyph's bitmap are
  dark and cannot be toggled. Findings: `BLANK` (a non-space glyph with no
  lit pixel), `SAME AS <char>` (another glyph has the same bitmap) and
  `OUTSIDE CELL x,y` (a lit pixel outside the cell, drawn red).
- **Sample strip.** The text-input string drawn by the screen text pass with
  the working strike at its own pixel size. Each change replaces the glyphs of
  one preview font in place and hands its atlas space back for the new pixels,
  so edits do not grow the font library or the atlas. The strike forces the
  screen GUI composite while it is picked.

## Controls

| Input | Action |
|---|---|
| Click a table cell | Select the character |
| Click the edit grid | Toggle the texel whose triangle (or square) was clicked |
| Set picker | Switch between LARGE, SMALL and the strikes |
| Character field + ADD GLYPH | Add an empty glyph for a codepoint the strike lacks (strikes only) |
| SAVE | Write the selected glyph into its header |
| REVERT | Discard unsaved edits to the selected glyph |
| RELOAD | Re-read the active header, discarding its unsaved edits |
| SCALE 1 / SCALE 2, Ctrl+= / Ctrl+- | Set `gui_scale` |
| SCREEN / PIXEL | Toggle the screen and pixelated (framebuffer) GUI composites (lattice sets only) |
| Text input | Sample text |
| F1 / `` ` `` | Command help overlay |
| F3 | Performance HUD |
| F8 / F7 / F9 | Screenshot / canvas screenshot / record toggle |
| Esc | Quit |

## Saving

SAVE rewrites only the quoted rows of the selected glyph's literal, and only
the characters of texels whose value changed; comments, constants, the switch
and every other glyph keep their bytes, and the file's line endings and
permissions are kept. The write goes to a temporary file in the same
directory, which then replaces the header. Where the platform cannot rename
over an existing file, the header is first moved to
`<header>.font-maker-backup` and moved back if the replacement fails; if even
that fails, the refusal names the backup, which holds the original.

SAVE refuses, leaving the file untouched, when the header changed on disk
since it was loaded (RELOAD it), when the glyph's literal is malformed, or
when the character has no literal. The engine's own text keeps the compiled
glyphs until the next build; rebuild to see a saved glyph in the editor's
widgets and everywhere else.

For a strike, SAVE rewrites only the hex digits of the selected glyph's
`BITMAP` rows whose value changed, keeping the file's hex letter case, line
endings and permissions, through the same temporary-file replacement. An
added glyph is saved as a new block before `ENDFONT`, copied from the
strike's first block (its `SWIDTH`, `DWIDTH` and `BBX`) under a
`STARTCHAR U+XXXX` name, and `CHARS` rises by one. SAVE refuses, leaving the
file untouched, when the strike changed on disk since it was loaded, when the
glyph's block cannot be rewritten in place, or when the bitmap is not the
block's size. Metrics are not editable. After a hand edit of a committed
strike, `python3 scripts/irreden_mono.py --diff` reports the glyph; that is
expected.

## Tests

```bash
python3 scripts/gui-verify.py IRFontMaker -- --font-maker-test table
python3 scripts/gui-verify.py IRFontMaker -- --font-maker-test edit
python3 scripts/gui-verify.py IRFontMaker -- --font-maker-test bdf-table
python3 scripts/gui-verify.py IRFontMaker -- --font-maker-test bdf-edit
python3 scripts/render-verify.py --target IRFontMaker
fleet-run IrredenEngineTest --gtest_filter='TrixelFont.*:FontMakerSource.*:FontMakerBdf.*'
```

- `table` checks the 63 cells and Space's empty state on both sets, then
  opens a copy of the LARGE header without the `K` case and checks that
  exactly `K` reads as missing.
- `edit` selects Space and toggles one texel through injected clicks, then
  checks that one source bit and the preview changed and that the texel is
  flagged as a lone triangle; checks the grid's triangle orientation against
  `(column + row)` parity; and checks the wrong-parity and duplicate-bitmap
  findings on synthetic edits.
- `sample` (the render-verify rows) edits E and captures the sample strip
  through both composites at `gui_scale` 1 and 2, then edits E in the
  Irreden Mono 6x12 strike and captures its native sample at `gui_scale` 1.
- `bdf-table` picks the 6x12 strike and checks its 106 cells, Space's empty
  state, the picker showing the strike and the lattice-only control hidden,
  then adds U+00E9 through the field and ADD GLYPH and checks the new empty
  cell.
- `bdf-edit` selects Space and toggles one pixel through injected clicks, then
  checks that exactly one working bit, the grid square and one pixel of the
  preview font's sample changed; then checks the duplicate and blank findings
  on synthetic edits.
- `FontMakerSource.*` round-trips both shipped headers through a save on
  temporary copies, checks the refusals, forces each replacement failure
  to prove the original survives, and compiles the saved copies.
- `FontMakerBdf.*` loads every committed strike, saves an edit and an added
  glyph on temporary copies (byte diff confined to the glyph's rows; the
  result reloads through the engine loader), checks the changed-on-disk and
  malformed refusals, lowercase hex and CRLF files, the findings, and that the
  preview strike matches the engine loader's.

No session saves into the shipped headers or the committed strikes.
