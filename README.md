# fltk-sys-ferrispad

FerrisPad's pinned patch of [fltk-sys](https://crates.io/crates/fltk-sys)
1.5.24, the raw bindings of [fltk-rs](https://github.com/fltk-rs/fltk-rs)
with their bundled FLTK 1.4.5 (through cfltk).

It is not a general-purpose fork. It exists so that
[FerrisPad](https://github.com/fedro86/ferrispad) can draw and edit
right-to-left paragraphs in FLTK's text display while the work is
evaluated. FerrisPad uses it from its `Cargo.toml`, pinned by commit:

```toml
[patch.crates-io]
fltk-sys = { git = "https://github.com/fedro86/fltk-sys-ferrispad", rev = "<commit>" }
```

## Where it starts from

The first commit is the `fltk-sys` 1.5.24 crate exactly as published on
crates.io. It was built from fltk-rs commit
[`fbc13b491ac5a4d2030cefde61d6659f714cedc4`](https://github.com/fltk-rs/fltk-rs/tree/fbc13b491ac5a4d2030cefde61d6659f714cedc4/fltk-sys),
as its `fltk-sys/.cargo_vcs_info.json` records. Each commit after it is
FerrisPad's patch, so `git diff <first commit> HEAD` shows the whole
patch.

## What the patch changes

`Fl_Text_Display` (and `Fl_Text_Editor`'s Left/Right keys) can lay a line
out in visual runs and right-align a right-to-left paragraph:

- `Fl_Text_Display::bidi_hook()` takes a callback that returns a line's
  visual runs. The application computes them (FerrisPad uses the Rust
  [`unicode-bidi`](https://crates.io/crates/unicode-bidi) crate); no
  bidi library is added to the C++ side.
- `paragraph_rtl()` sets a right-to-left paragraph.
- A line with no byte that can start a right-to-left character, in a
  paragraph that is not right-to-left, never calls the hook and is drawn
  by FLTK's unchanged code.
- cfltk and `fltk-sys/src/text.rs` expose the three functions to Rust.

The patch touches 7 files, +410 / −5 lines:

| File | Lines |
|------|-------|
| `fltk-sys/cfltk/fltk/src/Fl_Text_Display.cxx` | +327 / −5 |
| `fltk-sys/cfltk/fltk/FL/Fl_Text_Display.H` | +36 |
| `fltk-sys/cfltk/src/cfl_text.cpp` | +16 |
| `fltk-sys/src/text.rs` | +16 |
| `fltk-sys/cfltk/include/cfltk/cfl_text.h` | +7 |
| `fltk-sys/cfltk/fltk/src/Fl_Text_Editor.cxx` | +4 |
| `fltk-sys/build/source.rs` | +4 |

## Licenses

The upstream licenses apply unchanged, to the code and to the patch:

- fltk-rs and `fltk-sys`: MIT, `fltk-sys/LICENSE`;
- cfltk: MIT, `fltk-sys/cfltk/LICENSE`;
- FLTK: the GNU LGPL 2 with the FLTK exceptions, which allow static
  linking, `fltk-sys/cfltk/fltk/COPYING`;
- the libraries FLTK bundles keep their own files
  (`fltk-sys/cfltk/fltk/png/LICENSE`, `fltk-sys/cfltk/fltk/libdecor/LICENSE`,
  `fltk-sys/cfltk/fltk/src/xutf8/COPYING`, …).
