# fltk-sys-ferrispad

FerrisPad's pinned patch of [fltk-sys](https://crates.io/crates/fltk-sys)
1.5.24, the raw bindings of [fltk-rs](https://github.com/fltk-rs/fltk-rs)
with their bundled FLTK 1.4.5 (through cfltk).

It is not a general-purpose fork. It exists so that
[FerrisPad](https://github.com/fedro86/ferrispad) can draw and edit
right-to-left paragraphs in FLTK's text display. FerrisPad uses it from
its `Cargo.toml`, pinned by commit, never by branch:

```toml
[patch.crates-io]
fltk-sys = { git = "https://github.com/fedro86/fltk-sys-ferrispad", rev = "<commit>" }
```

Every commit a FerrisPad `Cargo.toml` pins has a tag here,
`<fltk-sys version>-ferrispad.<n>` (`1.5.24-ferrispad.1` is the first),
so it can always be fetched. Tags are never moved or deleted. How to
change this fork, and how to move it to a new `fltk-sys`, is in
FerrisPad's `docs/guides/BUILD_GUIDE.md`, *The FLTK fork*.

## Where it starts from

The first commit, `dcb760a`, is the `fltk-sys` 1.5.24 crate from
crates.io (sha256 `1c4875e0…`, built from fltk-rs commit
[`fbc13b491ac5a4d2030cefde61d6659f714cedc4`](https://github.com/fltk-rs/fltk-rs/tree/fbc13b491ac5a4d2030cefde61d6659f714cedc4/fltk-sys),
as its `fltk-sys/.cargo_vcs_info.json` records), with two differences
from the published crate:

- `fltk-sys/cfltk/fltk/src/Fl_win32.cxx` already has fltk-sys's own
  `cfltk/fltk.patch` applied, and it **must stay applied here**.
  `build/source.rs` runs `git apply` on Windows before it builds. That
  works in a crates.io copy, which is not in a git repository. Cargo
  fetches this fork as a git checkout, where the same command, run from
  `cfltk/fltk`, skips the patch without an error ("Skipped patch
  'src/Fl_win32.cxx'", exit code 0): with the crate's own file, the
  Windows build would lose the patch in silence. The file is compiled
  only on Windows, so the built library is the same on every platform;
- the 13 `Makefile`s under `fltk-sys/cfltk/fltk/` are missing (the
  top-level one and those in `cairo`, `documentation`, `examples`,
  `fltk-options`, `fluid`, `jpeg`, `libdecor/build`, `png`, `src`,
  `src/xutf8/utils`, `test` and `zlib`): the crate has 1656 files,
  `dcb760a` 1643. The build uses cmake, which reads none of them.

So `dcb760a` is not a byte-for-byte copy of the crate. A rebase onto a
later `fltk-sys` should start from the unpacked `.crate` file, not from
a cargo registry copy that a build may have changed.

Each commit after `dcb760a` is FerrisPad's patch, or this README, so
`git diff dcb760a HEAD -- fltk-sys` shows the whole patch. The README
commits change no code.

## What the patch changes

`Fl_Text_Display` can lay out a line with right-to-left text, and a
right-to-left paragraph, and `Fl_Text_Editor`'s Left and Right keys go by
the screen there. Most of the code is in one file of its own, `src/Fl_Text_Display_bidi.cxx`, whose head says how
it works:

- `Fl_Text_Display::bidi_hook()` takes a callback that returns the Unicode
  bidi levels of a line, as runs. The application computes them (FerrisPad uses the Rust
  [`unicode-bidi`](https://crates.io/crates/unicode-bidi) crate); no
  bidi library is added to the C++ side.
- `paragraph_rtl()` sets a right-to-left paragraph. It scrolls horizontally
  from its right edge: `scroll()`'s offset counts from there, and the
  scrollbar starts at its right end. For left-to-right paragraphs the offset
  is what it was.
- The 12 bidi control characters (U+202A to U+202E, U+2066 to U+2069, U+200E,
  U+200F, U+061C) have no shape in a font. They are shown as small signs: a box
  with the control's name, or a small flag for the last three, the marks. The
  text itself does not change. In a line that FLTK's own code draws, below, the
  sign is the name in guillemets. Word wrap counts the signs' widths.
- A line with no bidi control and no character that can be right to left, in a
  paragraph that is not right-to-left, never calls the hook and is drawn
  by FLTK's unchanged code.
- The callback's runs are checked before they are used: a line with bad
  runs is drawn by FLTK's unchanged code. So is a line longer than
  `BIDI_MAX_LINE` (16384 bytes), or one that changes direction too often
  (`BIDI_MAX_RUNS`), since each change costs time. A line's styles have no
  part in this.
- The last layouts are cached, at most 256 lines and 16 MB. A cached layout
  is used only when what it was made from is the same as now: the line's text,
  its styles, the number and size of their fonts, the tab stops, the paragraph's
  direction and width, the graphics driver and its scale. Three things are not
  compared. After two of them the application has to set the hook again, which
  empties the cache: another answer of the hook for the same text, and another
  font under a number that is in use (`Fl::set_font()`). The third is another
  graphics driver at the same address, since a driver is known by its address.
  Setting the hook again also gives the cache's memory back.
- Left and Right, also with Shift and Ctrl, move the cursor by screen order in
  and next to right-to-left text. Where two directions meet, one position in
  the text has two places on screen: `mCursorAfter` remembers which one the
  cursor is at, also after typing, Backspace, Delete, Undo and Redo.
  `move_left()`, `next_word()` and the other public functions keep FLTK's order
  of the text.
- In those lines a press starts a text drag only where the text or the space
  under the pointer is drawn as selected. FLTK asks for the nearest position,
  and beside a line that can be the start of a selected word: the press then
  moved the word.
- Up and Down keep their column in a right-to-left paragraph that is scrolled.
  An x left of the text area is negative there, and FLTK takes a negative kept x
  for none.
- A click far along a very long line, and Up and Down to there, no longer
  freeze the window. FLTK looks for the character under the pointer by measuring
  the text again from its start for each character it passes. `find_x()` now
  starts a few characters before the right one, which `bidi_find_near()` finds in
  a few measurements, and goes on as before. It finds the same character, but
  for a few rare lines (see the comment there).
- When the rows are laid out again (another text size, width, wrap mode or width
  of the line numbers) and no scroll was asked for, the text at the top of the
  view stays there, and the top row's number is worked out from it. FLTK keeps
  the number, which is another place in a wrapped text. After an edit that makes
  the rows higher or lower (Arabic letters, below) the cursor's row stays instead.
- `show_insert_position()` shows the cursor in three cases where FLTK can miss it.
  In a wrapped text over 16 KB FLTK goes to an estimated row number: if the
  cursor is not there, the view goes to the cursor's row, and at once if that is
  more than a window away: the walk to a far row number is slow. And when the rows it
  comes to are too short for the horizontal offset, FLTK corrects the offset and
  goes back to the old top row: now it stays. And when the rows it leaves limit
  that offset, FLTK went on with the old one, past a cursor at a row's start.
- `Fl_Text_Buffer::tab_distance()` reports the text as restyled, and nothing if
  the distance is the same. FLTK reports all of it as deleted and put back: the
  cursor went to the start, and the view to another place. A display that wraps
  at a column or a pixel does not count its rows again after it.
- A line end, a space or a tab is never part of a composed character
  (`fl_utf8_next_composed_char()`, `fl_utf8_previous_composed_char()`). In
  FLTK a zero-width joiner next to a newline ties the two together, and the
  text display then puts both lines in one row. Next to a space it ties the
  space to a letter, and in a line wrapped at that space the letter is drawn at
  the end of the row, but `line_end()` leaves it out. Nor is what follows a whole
  flag part of it: with a loose joiner there, Backspace left half of the flag.
- `Fl_Graphics_Driver::draw_on_baseline()` draws text of any fallback font
  on the current font's baseline. Only the Cairo driver (Linux) needs its
  own version.
- On Linux, a text display whose buffer holds an Arabic letter has rows as high
  as its letters need, each one measured with its own vowel marks
  (`src/Fl_Text_Display_arabic.cxx`, whose head says how), and as it had when
  it was typed, so that going on with a word never lowers them. The display counts
  the letters edit by edit, in an `Fl_Small_Map`. Its line numbers stay next to
  the text, and all its text is on one baseline. When an edit changes the rows,
  the cursor's row stays where it is on screen, to half a row. Without an Arabic
  letter nothing changes, and Windows and macOS never look for one.
  `same_rows_as()` gives two displays side by side the same rows.
  `Fl_Graphics_Driver::text_ink()` measures a text, once per font.
- After an undo or a redo, the next change of a `Fl_Text_Buffer` begins an undo
  action of its own, and so always clears the redo list. In FLTK it can join the
  action before, and the list stays: redo then applies an action made for another
  text, and damages the text. `close_undo_action()` does the same on request: a
  replacement of the whole text then stays an undo action of its own.
- The cursor never stands inside a CR LF, and Backspace and Delete take the two
  together. In FLTK the CR is a character of the line, so what is typed at the
  end of the line comes between them. `Fl_Text_Buffer::cursor_align()` takes a
  position inside to the one before the CR, for the cursor and for what a click
  finds, and `next_cursor()` is `next_char()` over both. `next_char()` and
  `prev_char()` still stop between them, since the layout of the lines needs it.
  So does a selection that the application makes. A right click beside a line
  that ends with a CR LF selects nothing, as beside one that ends with an LF, and
  a pasted CR LF takes the place of one character in overstrike mode. A lone CR
  is what it was.
- The text fields (`Fl_Input_`) keep an undo list of their own, with the same
  mistake: there redo can also write outside the text. After an undo or a redo,
  the next change of a field begins an undo action of its own too.
- `Fl_Graphics_Driver::place_in_text()` tells where a character stands in a
  text as the whole text is drawn, also inside a ligature. Only the GDI driver
  (Windows) can. The text display uses it for the cursor, clicks and the
  selection inside right-to-left text; elsewhere it measures parts of the text.
- On Windows the width of a text of 43,680 Arabic letters or more is measured in
  parts: Windows does not measure it whole, and FLTK did not notice. Windows does
  not draw it either: a line that long, not wrapped, is still blank. And in the
  lines that FLTK's own code draws, no isolate is in the text for Windows, which
  draws one as a dashed box: an embedding takes its place.
- cfltk and `fltk-sys/src/text.rs` expose the five functions to Rust.

The patch touches 21 files, +2896 / −120 lines (licence notices included):

| File | Lines |
|------|-------|
| `fltk-sys/cfltk/fltk/src/Fl_Text_Display_bidi.cxx` | +1699, new |
| `fltk-sys/cfltk/fltk/src/Fl_Text_Display_arabic.cxx` | +325, new |
| `fltk-sys/cfltk/fltk/src/Fl_Text_Display.cxx` | +268 / −55 |
| `fltk-sys/cfltk/fltk/FL/Fl_Text_Display.H` | +133 / −3 |
| `fltk-sys/cfltk/fltk/src/Fl_Small_Map.H` | +59, new |
| `fltk-sys/cfltk/fltk/src/fl_utf8.cxx` | +58 / −23 |
| `fltk-sys/cfltk/fltk/src/Fl_Text_Buffer.cxx` | +57 / −23 |
| `fltk-sys/cfltk/fltk/src/drivers/Cairo/Fl_Cairo_Graphics_Driver.cxx` | +45 |
| `fltk-sys/cfltk/fltk/src/drivers/GDI/Fl_GDI_Graphics_Driver_font.cxx` | +43 / −1 |
| `fltk-sys/cfltk/fltk/src/Fl_Graphics_Driver.cxx` | +27 |
| `fltk-sys/cfltk/fltk/src/Fl_Text_Editor.cxx` | +27 / −14 |
| `fltk-sys/cfltk/src/cfl_text.cpp` | +26 |
| `fltk-sys/src/text.rs` | +23 |
| `fltk-sys/cfltk/fltk/src/Fl_Input_.cxx` | +22 / −1 |
| `fltk-sys/build/source.rs` | +17 |
| `fltk-sys/cfltk/fltk/FL/Fl_Text_Buffer.H` | +17 |
| `fltk-sys/cfltk/fltk/src/drivers/Cairo/Fl_Cairo_Graphics_Driver.H` | +12 |
| `fltk-sys/cfltk/include/cfltk/cfl_text.h` | +11 |
| `fltk-sys/cfltk/fltk/FL/Fl_Graphics_Driver.H` | +10 |
| `fltk-sys/cfltk/fltk/src/Fl_win32.cxx` | +9, the notice only |
| `fltk-sys/cfltk/fltk/src/drivers/GDI/Fl_GDI_Graphics_Driver.H` | +8 |

## Licenses

The upstream licenses apply unchanged, to the code and to the patch:

- fltk-rs and `fltk-sys`: MIT, `fltk-sys/LICENSE`;
- cfltk: MIT, `fltk-sys/cfltk/LICENSE`;
- FLTK: the GNU LGPL 2 with the FLTK exceptions, which allow static
  linking, `fltk-sys/cfltk/fltk/COPYING`. Exception 3 there asks that
  changes to FLTK be provided under sections 1, 2 and 4 of the LGPL, and
  section 2(b) that the changed files "carry prominent notices stating
  that you changed the files and the date of any change". The fourteen FLTK
  files changed here carry that notice at their top (`src/Fl_win32.cxx`
  for fltk-sys's own patch, see *Where it starts from*), and the new files,
  `src/Fl_Text_Display_bidi.cxx`, `src/Fl_Text_Display_arabic.cxx` and
  `src/Fl_Small_Map.H`, say that they are not part of FLTK. A later change
  adds its date there;
- the libraries FLTK bundles keep their own files
  (`fltk-sys/cfltk/fltk/png/LICENSE`, `fltk-sys/cfltk/fltk/libdecor/LICENSE`,
  `fltk-sys/cfltk/fltk/src/xutf8/COPYING`, …).
