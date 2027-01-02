//
// Bidi layout of Fl_Text_Display's lines, for FerrisPad's fork of fltk-sys.
//
// *** THIS FILE IS NOT PART OF FLTK 1.4.5. ***
// Added by FerrisPad (https://github.com/fedro86/ferrispad) on 2026-12-27,
// from code first written in Fl_Text_Display.cxx on 2026-12-20; changed on
// 2026-12-28, 2026-12-29 and 2027-01-02. It is under the same license as FLTK,
// see the file "COPYING". Source of the changed library:
// https://github.com/fedro86/fltk-sys-ferrispad
//
// Fl_Text_Display.cxx includes this file at its end (it uses that file's
// masks), so no build file lists it.
//
// How it works
// ------------
// FLTK draws, measures and hit-tests a line in buffer order. That is wrong
// for a line with right-to-left text, so such a line, and every line of a
// right-to-left paragraph, is laid out here instead. All other lines stay
// on FLTK's own, unchanged path.
//
//  1. bidi_line_bounds() finds the logical line (up to its newline, not the
//     wrapped part on screen) and decides whether it needs this layout.
//  2. bidi_layout() looks for the line in the cache (below). A line that is
//     not there goes through steps 3 and 4 first.
//  3. The application's hook resolves the Unicode bidi levels of the logical
//     line, and returns those of the visual line as runs in logical order.
//     bidi_check_runs() trusts nothing in them: a line with bad runs is
//     drawn by FLTK's own path.
//  4. bidi_new_line() cuts the runs into pieces (one font and color, and tabs,
//     bidi controls and the spaces at a run's edges on their own), measures them, puts
//     them in visual order (rule L2) and gives each its x.
//     A piece is measured whole, as it is drawn. A place inside it is found
//     by bidi_advance(), which measures a part of its text so that every
//     character has the font it has in the whole piece.
//  5. bidi_handle_vline() draws the pieces, or finds the byte at an x;
//     bidi_x() gives the cursor's x.
//
// The cache
// ---------
// FLTK asks for the same line many times: it measures every visible line at
// each redraw, and again for a cursor move or a click. So the last layouts
// (Bidi_Line) are kept, for all text displays together, least recently used
// out first. Nothing tells the cache that something changed. Instead a layout
// is used again only when what it was made from is the same now: Bidi_Key, the
// logical line's text, and each piece's style, font number and size
// (bidi_is_current()). So an edit, an undo, new colors, another font, zoom,
// screen scale, width, wrap or direction gives a new layout, and a line that
// only moved keeps its own. Comparing costs far less than one measured word.
//
// The answer that FLTK's own path draws a line is kept too. It depends on
// less: Bidi_Key and the text. So nothing that decides who draws a line may
// look at its styles; they are not compared for such a line.
//
// Three things are not compared. The hook has to be a function of its
// arguments alone; setting it empties the cache. A font is known by its
// number: when an application gives a number that is in use another font
// (Fl::set_font()), it has to set the hook again. The graphics driver is known
// by its address.
//
// The cache holds no more than BIDI_CACHE_LINES lines and BIDI_CACHE_BYTES
// bytes. Only a draw, a click or a cursor move fills it.
//
// Each piece is drawn by one fl_draw() call inside an override (LRO or RLO
// ... PDF): a piece has one resolved level, so the override shows exactly
// the order the bidi algorithm gave, whatever the platform's own bidi would
// make of the piece alone. A selection inside a piece does not cut it: the
// piece is drawn whole, clipped to each part (as FLTK does for STR #2531),
// so Arabic letters keep joining across the selection's edge.
//
// The bidi controls
// -----------------
// The 12 characters that only change directions (U+202A..U+202E,
// U+2066..U+2069, U+200E, U+200F, U+061C) have no shape in any font. Here each
// is a piece of its own, one character wide to the cursor, and
// bidi_draw_sign() draws it: its name in a box, or a small flag for the three
// marks. So a line with one of them is laid out here, whatever its script.
// A line over the limits stays on FLTK's own path. There the platform puts each
// stretch of text in order, and no place inside it is known: bidi_named() writes
// a sign into that text instead.
//
// The end of this file moves the cursor by screen order (Left, Right, and by
// words), over the pieces of a layout.
//
// x coordinates in a layout are "from zero": from the text area's left edge,
// before horizontal scrolling. A left-to-right paragraph starts at 0, a
// right-to-left one at text_area.w and goes to the left, below 0 when it is
// wider than the text area.
//
// Horizontal scrolling
// --------------------
// mHorizOffset says how far the view is from the edge where the paragraphs
// start. For left-to-right paragraphs that is what it always was. For
// right-to-left ones it counts from the right edge, so the start of the lines
// stays in place when the window or the longest line changes. Its range is the
// same, 0 to longest_vline() - text_area.w. Only x_of_zero(), the scrollbar's
// value and the direction of a scroll by an amount on screen differ.
//

#include <math.h>

/* A logical line longer than this many bytes keeps FLTK's own drawing: the
 hook resolves all of it, for each visual line that is laid out. */
#define BIDI_MAX_LINE 16384

/* So does a visual line of this many bytes with more changes of direction
 (runs) than this. Each run is measured on its own, so a text that changes
 direction at each letter costs several times what FLTK's own path does. Up to
 this limit the first draw costs up to about 4.5 times as much as FLTK's own
 (one-letter words, in short lines), and the layout is made once. The cuts at
 styles do not count: FLTK's own path makes them too, and "The cache" above says
 why they cannot. Prose and source code stay below it: a foreign word in each
 sentence makes two runs per sentence, and ("word", 12), in a list makes three,
 in at least 12 bytes when the word has two letters or more. */
#define BIDI_MAX_RUNS(bytes) (128 + (bytes) / 4)

/* The most the cache holds: lines, and bytes of their text and pieces. It has
 to hold a page: FLTK asks for each line several times per draw, so a page that
 does not fit is laid out several times. A line of short words has less than
 1 KB, 16 KB of highlighted source with a token every two bytes about 300. */
#define BIDI_CACHE_LINES 256
#define BIDI_CACHE_BYTES (16 * 1024 * 1024)

/* Text looked at on one side of a space to know the space's width, in bytes. */
#define BIDI_SPACE_CONTEXT 16

/* The highest bidi level there is (UAX #9, BD2: max_depth + 1). */
#define BIDI_MAX_LEVEL 126

/* A piece's kind. (Windows' winspool.h has a BIDI_TEXT of its own.) */
enum { BIDI_TEXT_PIECE, BIDI_SPACES, BIDI_TAB, BIDI_SIGN };

/* Small, because a long line has thousands: 32 bytes. */
struct Fl_Text_Display::Bidi_Piece {
  double x, w;                 // from zero
  int font, size;              // what its style meant when it was measured
  unsigned short start, end;   // bytes of the visual line, in logical order
  unsigned char kind;          // BIDI_TEXT_PIECE, BIDI_SPACES (U+0020 only), BIDI_TAB or BIDI_SIGN (one character)
  unsigned char level;         // bidi level; odd: right to left
  unsigned char style;         // the STYLE_LOOKUP_MASK part of its style
  int rtl() const { return level & 1; }
};

/* What a layout depends on, beside the text and its styles. */
struct Bidi_Key {
  int textLen;          // bytes of the logical line, without its line ending
  int start, len;       // the visual line in it, without a line ending
  int rtl;              // whether the paragraph is a right-to-left one
  int rtlWidth;         // text_area.w (which can be -1) if it is, or 0
  double tab;           // the distance between tab stops
  const void *driver;   // what measures the text: the screen or, say, a printer
  float scale;          // the screen's scale

  bool operator==(const Bidi_Key &k) const {
    return textLen == k.textLen && start == k.start && len == k.len &&
           rtl == k.rtl && rtlWidth == k.rtlWidth && tab == k.tab && driver == k.driver &&
           scale == k.scale;
  }
};

/* The layout of one visual line. Its pieces are in visual order, from left
 to right. */
struct Fl_Text_Display::Bidi_Line {
  Bidi_Key key;
  bool laidOut;         // false: FLTK's own path draws the line
  bool noMemory;        // and only because there was no memory: not kept
  char *text;           // the logical line, without its line ending
  const char *str;      // the visual line, inside text
  int len;              // its length in bytes, without a line ending
  int startPos;         // its position in the buffer, at this use
  int vlineLen;         // its length as FLTK counts it (for position_style())
  Bidi_Piece *pieces;
  int nPieces, room;
  double width;

  Bidi_Line(const Bidi_Key &k) : key(k), laidOut(false), noMemory(false), text(NULL), str(NULL), len(k.len), startPos(0),
    vlineLen(0), pieces(NULL), nPieces(0), room(0), width(0) {}
  ~Bidi_Line() { free(pieces); free(text); }

  size_t bytes() const {
    return sizeof(*this) + key.textLen + 1 + sizeof(Bidi_Piece) * room;
  }

  // Appends a piece; returns false and sets noMemory when there is no memory.
  bool add(int start, int end, int kind, int style, int level) {
    if (start >= end) return true;
    if (nPieces == room) {
      int newRoom = room ? 2 * room : 16;
      Bidi_Piece *p = (Bidi_Piece*)realloc(pieces, sizeof(Bidi_Piece) * newRoom);
      if (!p) {
        noMemory = true;
        return false;
      }
      pieces = p;
      room = newRoom;
    }
    Bidi_Piece &p = pieces[nPieces++];
    p.start = start; p.end = end; p.kind = kind; p.style = style & STYLE_LOOKUP_MASK; p.level = level;
    p.x = p.w = 0; p.font = p.size = 0;
    return true;
  }

  // Gives back the room that is not used: all of it when FLTK draws the line.
  void trim() {
    if (!laidOut) nPieces = 0;
    if (nPieces == room) return;
    Bidi_Piece *p = nPieces ? (Bidi_Piece*)realloc(pieces, sizeof(Bidi_Piece) * nPieces) : NULL;
    if (!nPieces) free(pieces);
    else if (!p) return;
    pieces = p;
    room = nPieces;
  }

private:
  Bidi_Line(const Bidi_Line&);
  Bidi_Line &operator=(const Bidi_Line&);
};

static Fl_Text_Display::Bidi_Hook bidi_hook_ = NULL;

/* The cache: the most recently used line first. */
static Fl_Text_Display::Bidi_Line *bidi_cache[BIDI_CACHE_LINES];
static int bidi_cached = 0;
static size_t bidi_cached_bytes = 0;

/* Room for the longest piece as it is drawn (bidi_override() adds up to four
 characters of 3 bytes) or measured. */
static char bidi_buf[BIDI_MAX_LINE + 12];

static void bidi_drop_last() {
  Fl_Text_Display::Bidi_Line *line = bidi_cache[--bidi_cached];
  bidi_cached_bytes -= line->bytes();
  delete line;
}

/* Moves the cache's line i to the front. */
static Fl_Text_Display::Bidi_Line *bidi_to_front(int i) {
  Fl_Text_Display::Bidi_Line *line = bidi_cache[i];
  memmove(bidi_cache + 1, bidi_cache, i * sizeof(*bidi_cache));
  return bidi_cache[0] = line;
}

/* Puts a new line in the cache, which then owns it. */
static Fl_Text_Display::Bidi_Line *bidi_keep(Fl_Text_Display::Bidi_Line *line) {
  while (bidi_cached && (bidi_cached == BIDI_CACHE_LINES ||
                         bidi_cached_bytes + line->bytes() > BIDI_CACHE_BYTES))
    bidi_drop_last();
  bidi_cache[bidi_cached] = line;
  bidi_cached_bytes += line->bytes();
  return bidi_to_front(bidi_cached++);
}

static void bidi_forget_signs();

/** Sets the bidi hook, for every text display. NULL turns the layout off. */
void Fl_Text_Display::bidi_hook(Bidi_Hook hook) {
  while (bidi_cached) bidi_drop_last();
  bidi_forget_signs();
  bidi_hook_ = hook;
}

/** Returns the bidi hook, or NULL. */
Fl_Text_Display::Bidi_Hook Fl_Text_Display::bidi_hook() { return bidi_hook_; }

/** Lays the paragraphs out from the right, right to left (nonzero), or from
 the left, each line in the direction the bidi hook gives it (0). */
void Fl_Text_Display::paragraph_rtl(int rtl) {
  rtl = rtl ? 1 : 0;
  if (rtl == mParagraphRTL) return;
  mParagraphRTL = rtl;
  mCursorPreferredXPos = NO_PREFERRED_X;
  display_needs_recalc();
  redraw();
}

static bool bidi_is_continuation(char c) { return (c & 0xC0) == 0x80; }

/* Where to cut the text from..to of s (up to end) near at when looking for a
 character in it: the last one that begins at or before at, or else the first
 one after from, or from when there is no other. It goes through the characters
 as fl_utf8_next_composed_char() does, from one that begins at from, so it never
 cuts an emoji sequence. It measures nothing. */
static int bidi_cut(const char *s, int from, int at, int to, int end) {
  int mid = from, next = from;
  while (next <= at) {
    mid = next;
    next = max(mid + 1, (int)(fl_utf8_next_composed_char(s + mid, s + end) - s));
  }
  return mid == from && next < to ? next : mid;
}

/* The names of the bidi controls. */
#define BIDI_CONTROLS 12
static const char bidi_names[BIDI_CONTROLS][4] = {
  "LRM", "RLM", "LRE", "RLE", "PDF", "LRO", "RLO", "LRI", "RLI", "FSI", "PDI", "ALM"
};

/* The name of the bidi control that begins at s, or NULL when another character
 does. *len gets its bytes. */
static const char *bidi_control(const char *s, const char *end, int *len) {
  if (*s != '\xE2' && *s != '\xD8') return NULL;
  if (*s == '\xD8') {
    *len = 2;
    return end - s >= 2 && s[1] == '\x9C' ? bidi_names[11] : NULL; // U+061C
  }
  if (end - s < 3) return NULL;
  *len = 3;
  unsigned char b = s[1], c = s[2];
  if (b == 0x80 && c >= 0x8E && c <= 0x8F) return bidi_names[c - 0x8E];
  if (b == 0x80 && c >= 0xAA && c <= 0xAE) return bidi_names[2 + c - 0xAA];
  if (b == 0x81 && c >= 0xA6 && c <= 0xA9) return bidi_names[7 + c - 0xA6];
  return NULL;
}

/* LRM, RLM and ALM: ordinary in Arabic and Hebrew text, so their sign is small. */
static bool bidi_is_direction_mark(const char *name) { return name[2] == 'M'; }

/* The size of the name in a sign's box, for text of this size. */
static int bidi_name_size(int size) { return max(8, (5 * size + 4) / 8); }

/* The width of a mark's flag. */
static int bidi_flag_width(int size) { return max(3, size / 4); }

/* What was measured for the signs next to text of one font and size: word wrap
 asks for it at every sign of a row, at every key. Like a layout, it is for one
 graphics driver and scale, and setting the hook forgets it. */
struct Bidi_Signs {
  Fl_Font font;
  int size;                       // 0: not in use
  const void *driver;
  float scale;
  int top, bottom;                // the rows of pixels the names have ink in, from the baseline
  int width[BIDI_CONTROLS];       // of the sign
  int wrapWidth[BIDI_CONTROLS];   // see bidi_wrap_width(); 0: not measured yet
};

/* The fonts and sizes kept: more than a text's styles usually have. */
#define BIDI_SIGN_FONTS 8
static Bidi_Signs bidi_signs[BIDI_SIGN_FONTS];
static void bidi_forget_signs() {
  for (int i = 0; i < BIDI_SIGN_FONTS; i++) bidi_signs[i].size = 0;
}

/* Those for text of the current font. */
static Bidi_Signs &bidi_measured_signs() {
  static int next = 0;
  Fl_Font font = fl_font();
  int size = fl_size();
  const void *driver = fl_graphics_driver;
  float scale = fl_graphics_driver->scale();
  for (int i = 0; i < BIDI_SIGN_FONTS; i++) {
    Bidi_Signs &m = bidi_signs[i];
    if (m.size == size && m.font == font && m.driver == driver && m.scale == scale) return m;
  }
  Bidi_Signs &m = bidi_signs[next];
  next = (next + 1) % BIDI_SIGN_FONTS;
  m.font = font;
  m.size = size;
  m.driver = driver;
  m.scale = scale;
  fl_font(FL_HELVETICA_BOLD, bidi_name_size(size));
  int dx, dy, w, h;
  fl_text_extents("RLEPDFOSI", dx, dy, w, h); // every letter of the names
  m.top = dy - 1; // dy can be rounded down to the baseline
  m.bottom = dy + h;
  for (int i = 0; i < BIDI_CONTROLS; i++) {
    const char *name = bidi_names[i];
    // a pixel of room on each side; for a name the border and the room inside it, too
    m.width[i] = bidi_is_direction_mark(name) ? bidi_flag_width(size) + max(1, size / 12) + 2
                                              : (int)ceil(fl_width(name)) + 7;
    m.wrapWidth[i] = 0;
  }
  fl_font(font, size);
  return m;
}

/* A control's place in the arrays above. */
static int bidi_number(const char *name) { return (int)((name - bidi_names[0]) / sizeof(bidi_names[0])); }

/* The width of a sign next to text of the current font. */
static int bidi_sign_width(const char *name) {
  return bidi_measured_signs().width[bidi_number(name)];
}

/* Draws the sign of a bidi control in the current color, for text of the current
 font at x on this baseline. */
static void bidi_draw_sign(const char *s, int n, int x, int baseline) {
  int len;
  const char *name = bidi_control(s, s + n, &len);
  if (!name) return;
  Fl_Font font = fl_font();
  int size = fl_size(), w = bidi_sign_width(name) - 2;
  x++;
  if (bidi_is_direction_mark(name)) {
    // A stem with a flag at its top that points where the mark says; the
    // Arabic one has a foot as well.
    int capitals = (7 * size + 5) / 10; // about their height
    int flag = bidi_flag_width(size), stem = w - flag;
    bool left = name[0] != 'L';
    int flagTop = baseline - capitals;
    fl_rectf(left ? x + flag : x, flagTop, stem, capitals);
    for (int i = 0; i < flag; i++) // a triangle of whole pixels
      fl_rectf(left ? x + flag - 1 - i : x + stem + i, flagTop + i, 1, max(1, 2 * (flag - i) - 1));
    if (name[0] == 'A') fl_rectf(x, baseline - stem, flag, stem);
    return;
  }
  // The name, a free pixel above and below it, and the border, in the middle of
  // the height that the text's font has around the baseline, so inside the row. In
  // a font too low for that, only the border's two sides are drawn.
  const Bidi_Signs &m = bidi_measured_signs();
  int height = fl_height(), ink = m.bottom - m.top, border = ink + 4 <= height ? 2 : 0, h = ink + 2 * border;
  int y = baseline + fl_descent() - height + (height - h) / 2;
  if (border) fl_rect(x, y, w, h);
  else {
    fl_yxline(x, y, y + h - 1);
    fl_yxline(x + w - 1, y, y + h - 1);
  }
  fl_font(FL_HELVETICA_BOLD, bidi_name_size(size));
  fl_draw(name, x + 2, y + border - m.top);
  fl_font(font, size);
}

/* An isolate, LRI and PDI, keeps a sign in letters apart from the text around it.
 Not on Windows, which draws each of the two as a dashed box, in any font, and
 orders nothing by them. The guillemets are enough there, but in right-to-left
 text the single one of a mark points the other way. */
#ifdef _WIN32
# define BIDI_SIGN_START ""
# define BIDI_SIGN_END ""
#else
# define BIDI_SIGN_START "\xE2\x81\xA6"
# define BIDI_SIGN_END "\xE2\x81\xA9"
#endif

/* Writes a bidi control into the text for the platform; returns its bytes. For
 the same reason an isolate is written as an embedding on Windows: LRE, RLE and
 PDF have no shape there, and order the text. Only nearly the same: a PDI with
 no isolate to end becomes a PDF, which can end an RLE or RLO around it, and an FSI
 is always written as LRE, whatever its text begins with. */
static int bidi_put_control(char *d, const char *s, int len, const char *name) {
#ifdef _WIN32
  if (name[2] == 'I') s = name[0] == 'P' ? "\xE2\x80\xAC" : name[0] == 'R' ? "\xE2\x80\xAB" : "\xE2\x80\xAA";
#else
  (void)name;
#endif
  memcpy(d, s, len);
  return len;
}

/* The n bytes of s with a sign in letters at each bidi control, for FLTK's own
 path: before one that begins a stretch of text and after one that ends it, so
 that both stand outside it. Kept apart, a sign has no part in the order of the text around
 it. The caller frees it; *out gets its bytes. NULL: no memory. */
static char *bidi_named(const char *s, int n, int *out) {
  const char *end = s + n, *name;
  int len, controls = 0;
  for (const char *c = s; c < end; c++) if (bidi_control(c, end, &len)) controls++;
  char *text = (char*)malloc(n + 13 * controls + 1), *d = text;
  if (!text) return NULL;
  while (s < end) {
    if (!(name = bidi_control(s, end, &len))) {
      *d++ = *s++;
      continue;
    }
    bool ends = name[0] == 'P'; // PDF, PDI
    if (ends) d += bidi_put_control(d, s, len, name);
    d += sprintf(d, "%s", BIDI_SIGN_START);
    if (!bidi_is_direction_mark(name)) d += sprintf(d, "\xC2\xAB%s\xC2\xBB", name); // in guillemets
    else d += sprintf(d, "\xE2\x80%s", name[0] == 'L' ? "\xBA" : "\xB9"); // a single one
    d += sprintf(d, "%s", BIDI_SIGN_END);
    if (!ends) d += bidi_put_control(d, s, len, name);
    s += len;
  }
  *out = (int)(d - text);
  return text;
}

/* The width and the drawing of text on FLTK's own path that has bidi controls. */
static double bidi_named_width(const char *s, int n) {
  char *text = bidi_named(s, n, &n);
  double w = text ? fl_width(text, n) : 0;
  free(text);
  return w;
}
static void bidi_draw_named(const char *s, int n, int x, int baseline, bool onBaseline) {
  char *text = bidi_named(s, n, &n);
  if (text && onBaseline) fl_graphics_driver->draw_on_baseline(text, n, x, baseline);
  else if (text) fl_draw(text, n, x, baseline);
  free(text);
}

/* The room a bidi control in the current font takes in a line that may have to be
 wrapped: the wider one of its two signs. Which one is drawn depends on the whole line,
 and an edit measures only the rows around it. */
static double bidi_wrap_width(const char *s, int n) {
  int len, i = bidi_number(bidi_control(s, s + n, &len));
  Bidi_Signs &m = bidi_measured_signs();
  if (!m.wrapWidth[i]) m.wrapWidth[i] = max((int)ceil(bidi_named_width(s, n)), m.width[i]);
  return m.wrapWidth[i];
}

/* Whether the hook's runs (three ints each: first byte, byte after the last,
 level) cover the bytes start..end of text in order, with no gap and no
 overlap, each at a character's first byte and with a level that exists. */
static bool bidi_check_runs(const int *runs, int n, const char *text, int start, int end) {
  int next = start;
  for (int i = 0; i < n; i++) {
    const int *r = runs + 3*i;
    if (r[0] != next || r[1] <= r[0] || r[1] > end) return false;
    if (r[2] < 0 || r[2] > BIDI_MAX_LEVEL) return false;
    if (bidi_is_continuation(text[r[0]])) return false;
    next = r[1];
  }
  return next == end;
}

/* Rule L2: from logical to visual order. From the highest level to the lowest
 odd one, turns around every sequence of pieces at that level or higher. */
static void bidi_reorder(Fl_Text_Display::Bidi_Piece *p, int n) {
  int highest = 0, lowestOdd = BIDI_MAX_LEVEL + 1;
  for (int i = 0; i < n; i++) {
    if (p[i].level > highest) highest = p[i].level;
    if (p[i].rtl() && p[i].level < lowestOdd) lowestOdd = p[i].level;
  }
  for (int level = highest; level >= lowestOdd; level--) {
    for (int i = 0; i < n; i++) {
      if (p[i].level < level) continue;
      int j = i;
      while (j + 1 < n && p[j+1].level >= level) j++;
      for (int a = i, b = j; a < b; a++, b--) {
        Fl_Text_Display::Bidi_Piece t = p[a]; p[a] = p[b]; p[b] = t;
      }
      i = j;
    }
  }
}

/* Whether the byte at pos, one of 0xD6 or more, begins a character that can
 make its line need the bidi layout: a right-to-left letter or mark, or a bidi
 control. By the blocks that Unicode keeps for right-to-left
 scripts, assigned or not: U+0590..U+08FF, U+FB1D..U+FDFF, U+FE70..U+FEFF,
 U+10800..U+10FFF and U+1E800..U+1EFFF (a few neighbors get in too; the hook
 says no to them). So Chinese, Japanese, Korean and emoji lines do not pay
 for the hook. Not U+FE0F, which many emoji have: a line that gets in is also
 clicked and stepped through by the rules for right-to-left text. */
static bool bidi_may_need_layout(const Fl_Text_Buffer *buffer, int pos, int length) {
  unsigned char c = buffer->byte_at(pos);
  if (c < 0xE0) return true; // U+0580..U+07FF
  if (c != 0xE0 && c != 0xE2 && c != 0xEF && c != 0xF0) return false;
  if (length - pos < 3) return false; // a cut character
  unsigned char d = buffer->byte_at(pos + 1), e = buffer->byte_at(pos + 2);
  switch (c) {
    case 0xE0: return d <= 0xA3;                         // U+0800..U+08FF
    case 0xE2: return (d == 0x80 && ((e >= 0x8E && e <= 0x8F) || (e >= 0xAA && e <= 0xAE))) ||
                      (d == 0x81 && e >= 0xA6 && e <= 0xA9); // a bidi control
    case 0xEF: return d >= 0xAC && d <= 0xBB && d != 0xB8; // U+FB00..U+FEFF, less U+FE00..U+FE3F
    default:   return d == 0x90 || d == 0x9E;            // U+10000, U+1E000
  }
}

/*
 Finds the logical line around lineStartPos, the start of a visual line:
 the positions of its first byte and of its newline (or of the text's end).
 Returns false when FLTK's own path draws that line: there is no hook, the
 line is longer than BIDI_MAX_LINE, or its paragraph is not right to left
 and no character in it can be right to left or is a bidi control. It copies nothing
 and reads at most about BIDI_MAX_LINE bytes each way.
 */
bool Fl_Text_Display::bidi_line_bounds(int lineStartPos, int *start, int *end) const {
  if (!bidi_hook_ || !mBuffer || lineStartPos < 0) return false;
  int s = lineStartPos;
  while (s > 0 && *mBuffer->address(s - 1) != '\n') {
    if (lineStartPos - s >= BIDI_MAX_LINE) return false;
    s--;
  }
  bool candidate = mParagraphRTL != 0;
  int e = s;
  for (int length = mBuffer->length(); e < length; e++) {
    unsigned char c = *mBuffer->address(e);
    if (c == '\n') break;
    if (e - s >= BIDI_MAX_LINE) return false;
    if (c >= 0xD6 && !candidate) candidate = bidi_may_need_layout(mBuffer, e, length);
  }
  *start = s;
  *end = e;
  return candidate;
}

/* Whether a layout with the right key is still the layout of the visual line
 at lineStartPos, whose logical line begins at logStart: the same text, and in
 each piece the same style, which still means the same font. */
bool Fl_Text_Display::bidi_is_current(const Bidi_Line &line, int logStart,
                                      int lineStartPos, int lineLen) const {
  for (int i = 0; i < line.key.textLen; i++)
    if (*mBuffer->address(logStart + i) != line.text[i]) return false;
  if (!line.laidOut) return true; // decided from the text and the key alone
  for (int k = 0; k < line.nPieces; k++) {
    const Bidi_Piece &p = line.pieces[k];
    for (int i = p.start; i < p.end; i++)
      if (!bidi_is_continuation(line.str[i]) &&
          ((position_style(lineStartPos, lineLen, i) ^ p.style) & STYLE_LOOKUP_MASK))
        return false;
    string_width("", 0, p.style); // sets the style's font
    if (fl_font() != p.font || fl_size() != p.size) return false;
  }
  return true;
}

/*
 The layout of the visual line of lineLen bytes at lineStartPos, from the
 cache or new. The cache owns it, and may free it at the next call. NULL when
 FLTK's own path draws the line: see bidi_line_bounds(), or the hook says that
 the line reads left to right without bidi controls (0 runs) or cannot be laid out, or its runs are
 bad or too many, or there is no memory for them (asked again next time).
 */
Fl_Text_Display::Bidi_Line *Fl_Text_Display::bidi_layout(int lineStartPos, int lineLen) const {
  int logStart, logEnd;
  if (!bidi_line_bounds(lineStartPos, &logStart, &logEnd)) return NULL;
  Bidi_Key key;
  key.textLen = logEnd - logStart;
  // A CRLF file's CR ends the line: nothing to draw, and a separate
  // paragraph to the bidi algorithm.
  if (key.textLen > 0 && *mBuffer->address(logEnd - 1) == '\r') key.textLen--;
  key.start = min(lineStartPos - logStart, key.textLen);
  key.len = min(max(lineLen, 0), key.textLen - key.start);
  key.rtl = mParagraphRTL;
  key.rtlWidth = mParagraphRTL ? text_area.w : 0;
  key.tab = col_to_x(mBuffer->tab_distance());
  key.driver = fl_graphics_driver;
  key.scale = fl_graphics_driver->scale();

  Bidi_Line *line = NULL;
  for (int i = 0; i < bidi_cached && !line; i++)
    if (bidi_cache[i]->key == key &&
        bidi_is_current(*bidi_cache[i], logStart, lineStartPos, lineLen))
      line = bidi_to_front(i);
  if (!line) {
    line = new Bidi_Line(key);
    line->text = mBuffer->text_range(logStart, logStart + key.textLen);
    if (!line->text) {
      delete line;
      return NULL;
    }
    line->startPos = lineStartPos;
    line->vlineLen = lineLen;
    line->laidOut = bidi_new_line(*line);
    if (line->noMemory) {
      delete line;
      return NULL;
    }
    line->trim();
    bidi_keep(line);
  }
  // The line may have moved since it was laid out.
  line->startPos = lineStartPos;
  line->vlineLen = lineLen;
  return line->laidOut ? line : NULL;
}

/* Lays out a line of which the key, the text and the position are known.
 Returns false when FLTK's own path draws it. That answer is kept without the
 line's styles, so they must have no part in it. */
bool Fl_Text_Display::bidi_new_line(Bidi_Line &line) const {
  int start = line.key.start, end = start + line.len;
  line.str = line.text + start;
  if (line.len == 0) return mParagraphRTL != 0; // no pieces, only a cursor

  int fewRuns[3*32];
  int *runs = fewRuns;
  int n = bidi_hook_(line.text, line.key.textLen, start, end, mParagraphRTL, runs, 32);
  if (n <= 0 || n > line.len || n > BIDI_MAX_RUNS(line.len)) return false;
  if (n > 32) {
    runs = (int*)malloc(sizeof(int) * 3 * n);
    if (!runs) {
      line.noMemory = true;
      return false;
    }
    if (bidi_hook_(line.text, line.key.textLen, start, end, mParagraphRTL, runs, n) != n) {
      free(runs);
      return false;
    }
  }
  bool ok = bidi_check_runs(runs, n, line.text, start, end) &&
            bidi_add_pieces(line, runs, n, start);
  if (runs != fewRuns) free(runs);
  if (!ok) return false;

  bidi_measure_pieces(line);
  bidi_reorder(line.pieces, line.nPieces);
  // x, from the paragraph's start edge: tab stops count from there
  double tab = line.key.tab;
  double d = 0;
  for (int k = 0; k < line.nPieces; k++) {
    Bidi_Piece &p = line.pieces[mParagraphRTL ? line.nPieces - 1 - k : k];
    if (p.kind == BIDI_TAB && tab > 0) p.w = (int(d/tab) + 1) * tab - d;
    p.x = mParagraphRTL ? text_area.w - d - p.w : d;
    d += p.w;
  }
  line.width = d;
  return true;
}

/* Cuts the checked runs (offsets into the logical line, where the visual line
 begins at byte start) into pieces, in logical order. */
bool Fl_Text_Display::bidi_add_pieces(Bidi_Line &line, const int *runs, int n, int start) const {
  const char *s = line.str, *lineEnd = s + line.len;
  int len;
  for (int r = 0; r < n; r++) {
    int i = runs[3*r] - start, runEnd = runs[3*r+1] - start, level = runs[3*r+2];
    while (i < runEnd) {
      int style = position_style(line.startPos, line.vlineLen, i);
      if (s[i] == '\t') {
        if (!line.add(i, i + 1, BIDI_TAB, style, level)) return false;
        i++;
        continue;
      }
      if (bidi_control(s + i, lineEnd, &len)) {
        if (!line.add(i, i + len, BIDI_SIGN, style, level)) return false;
        i += len;
        continue;
      }
      int e = i;
      do {
        do e++; while (e < runEnd && bidi_is_continuation(s[e]));
      } while (e < runEnd && s[e] != '\t' && !bidi_control(s + e, lineEnd, &len) &&
               !((position_style(line.startPos, line.vlineLen, e) ^ style) & STYLE_LOOKUP_MASK));
      int a = i, b = e; // the text between the spaces at its two ends
      while (a < e && s[a] == ' ') a++;
      while (b > a && s[b-1] == ' ') b--;
      if (!line.add(i, a, BIDI_SPACES, style, level) ||
          !line.add(a, b, BIDI_TEXT_PIECE, style, level) ||
          !line.add(b, e, BIDI_SPACES, style, level))
        return false;
      i = e;
    }
  }
  return true;
}

/*
 The widths of the pieces, still in logical order (tabs excepted).

 The width of a space depends on the text around it: in one layout of the
 whole line it can take the font of either neighbor, an Arabic font for
 example. Alone it would always get the main font's width. So it is what the
 text around it gets wider by when the spaces are there.
 */
void Fl_Text_Display::bidi_measure_pieces(Bidi_Line &line) const {
  const char *s = line.str;
  int from = 0, to = 0; // the text of one font, without tabs and signs, around piece k
  for (int k = 0; k < line.nPieces; k++) {
    Bidi_Piece &p = line.pieces[k];
    string_width("", 0, p.style); // sets the style's font
    p.font = fl_font();
    p.size = fl_size();
    if (p.kind == BIDI_TAB) continue; // depends on its x
    if (p.kind == BIDI_SIGN) {
      int len;
      p.w = bidi_sign_width(bidi_control(s + p.start, s + p.end, &len));
      continue;
    }
    if (p.start >= to) {
      from = p.start;
      for (int j = k; j < line.nPieces; j++) {
        const Bidi_Piece &q = line.pieces[j];
        if (q.kind == BIDI_TAB || q.kind == BIDI_SIGN || ((q.style ^ p.style) & STYLE_LOOKUP_MASK)) break;
        to = q.end;
      }
    }
    if (p.kind == BIDI_TEXT_PIECE) {
      p.w = bidi_text_width(line, p, p.start, p.end, 0, 0);
      continue;
    }
    int a = max(from, p.start - BIDI_SPACE_CONTEXT);
    while (a < p.start && bidi_is_continuation(s[a])) a++;
    int b = min(to, p.end + BIDI_SPACE_CONTEXT);
    while (b < to && bidi_is_continuation(s[b])) b++;
    int n = b - a;
    memcpy(bidi_buf, s + a, n);
    p.w = string_width(bidi_buf, n, p.style);
    // the same without the spaces; a non-joiner keeps the two sides apart
    n = p.start - a;
    memcpy(bidi_buf + n, "\xE2\x80\x8C", 3); // ZWNJ
    n += 3;
    memcpy(bidi_buf + n, s + p.end, b - p.end);
    n += b - p.end;
    p.w -= string_width(bidi_buf, n, p.style);
    if (p.w < 0) p.w = 0;
  }
}

/* Whether the character at s joins the letter before it: a letter of Arabic,
 Syriac or N'Ko, not a digit, a sign or the hamza. */
static bool bidi_joins(const char *s, const char *end) {
  int len;
  unsigned c = fl_utf8decode(s, end, &len);
  return c == 0x0620 || (c >= 0x0622 && c <= 0x064A) || (c >= 0x066E && c <= 0x06D3) ||
         c == 0x06D5 || (c >= 0x06EE && c <= 0x06EF) || (c >= 0x06FA && c <= 0x06FF) ||
         (c >= 0x0710 && c <= 0x07EA && !(c >= 0x07A6 && c <= 0x07C9)) ||
         (c >= 0x08A0 && c <= 0x08C9);
}

/* Whether c has no shape and no width of its own: a non-joiner or a joiner. (A
 bidi control has a sign.) */
static bool bidi_is_invisible(unsigned c) { return c == 0x200C || c == 0x200D; }

/* Whether c is a mark on the letter before it, or invisible. */
static bool bidi_is_mark(unsigned c) {
  return bidi_is_invisible(c) || (c >= 0x0300 && c <= 0x036F) ||
         (c >= 0x0591 && c <= 0x05C7 && c != 0x05BE && c != 0x05C0 && c != 0x05C3 &&
          c != 0x05C6) ||
         (c >= 0x0610 && c <= 0x061A) || (c >= 0x064B && c <= 0x065F) || c == 0x0670 ||
         (c >= 0x06D6 && c <= 0x06DC) || (c >= 0x06DF && c <= 0x06E4) ||
         (c >= 0x06E7 && c <= 0x06E8) || (c >= 0x06EA && c <= 0x06ED) ||
         (c >= 0x08D3 && c <= 0x08FF && c != 0x08E2) || (c >= 0xFE00 && c <= 0xFE0F) ||
         (c >= 0xFE20 && c <= 0xFE2F);
}

/* Whether c belongs to no script: a sign, a space, an ASCII digit, a mark.
 It is drawn in the font of the letters around it, which can be another one
 than when it stands alone. By blocks: a letter-like sign may count as a
 letter, and the other way around, only where both have the same font. */
static bool bidi_is_sign(unsigned c) {
  if (c < 0x80) return !((c | 0x20) >= 'a' && (c | 0x20) <= 'z');
  if (c < 0xC0) return c != 0xAA && c != 0xBA;
  return c == 0xD7 || c == 0xF7 || (c >= 0x02B9 && c <= 0x02DF) || c == 0x060C ||
         c == 0x061B || c == 0x061F || c == 0x0640 || c == 0x06DD || c == 0xFD3E ||
         c == 0xFD3F || (c >= 0x2000 && c <= 0x2BFF) || (c >= 0x2E00 && c <= 0x2E7F) ||
         (c >= 0x3000 && c <= 0x3004) || (c >= 0x3008 && c <= 0x3020) ||
         (c >= 0xFE10 && c <= 0xFE6F) || (c >= 0xFF00 && c <= 0xFF20) || c >= 0x1D000 ||
         bidi_is_mark(c);
}

/* The first byte from s on that is not part of a mark. */
static const char *bidi_skip_marks(const char *s, const char *end) {
  int len;
  while (s < end && bidi_is_mark(fl_utf8decode(s, end, &len))) s += len;
  return s;
}

/* Writes the bytes from..upTo of a text piece into bidi_buf as they are drawn,
 inside an override, and returns their number. Where that cuts a word of
 joined letters, a joiner keeps the letter at the cut in the form it has in
 the whole word: its final form can be much wider. So no cut is before a
 mark, only after it. (Not in Arabic text that an override turns to go from
 left to right: there a joiner after the text changes its first letter.) The
 bytes gap..gapEnd, spaces, are left out; a non-joiner keeps their two sides
 apart. */
static int bidi_override(Fl_Text_Display::Bidi_Line &line, const Fl_Text_Display::Bidi_Piece &p,
                         int from, int upTo, int gap, int gapEnd) {
  const char *end = line.str + p.end;
  memcpy(bidi_buf, p.rtl() ? "\xE2\x80\xAE" : "\xE2\x80\xAD", 3); // RLO, LRO
  int n = 3;
  if (gap < gapEnd) {
    memcpy(bidi_buf + n, line.str + from, gap - from);
    n += gap - from;
    memcpy(bidi_buf + n, "\xE2\x80\x8C", 3); // ZWNJ
    n += 3;
    from = gapEnd;
  }
  memcpy(bidi_buf + n, line.str + from, upTo - from);
  n += upTo - from;
  if (n == 3) return 0;
  if (p.rtl() && upTo < p.end && bidi_joins(line.str + upTo, end)) {
    memcpy(bidi_buf + n, "\xE2\x80\x8D", 3); // ZWJ
    n += 3;
  }
  memcpy(bidi_buf + n, "\xE2\x80\xAC", 3);   // PDF
  return n + 3;
}

/* The width of the bytes from..upTo of a text piece, without gap..gapEnd, as
 drawn. */
double Fl_Text_Display::bidi_text_width(Bidi_Line &line, const Bidi_Piece &p, int from, int upTo,
                                        int gap, int gapEnd) const {
  int n = bidi_override(line, p, from, upTo, gap, gapEnd);
  return n ? string_width(bidi_buf, n, p.style) : 0;
}

/* The first letter at or after s, or end. */
static const char *bidi_skip_signs(const char *s, const char *end) {
  int len;
  while (s < end && bidi_is_sign(fl_utf8decode(s, end, &len))) s += len;
  return s;
}

/* The first byte after the character at s and its marks: all of an emoji
 sequence, since a part of one can have another width. */
static const char *bidi_skip_letter(const char *s, const char *end) {
  if (s >= end) return end;
  const char *next = fl_utf8_next_composed_char(s, end);
  // It can go past the end, and back after bytes that are not UTF-8.
  if (next >= end) return end;
  return bidi_skip_marks(next > s ? next : s + 1, end);
}

/*
 The distance from a piece's logical start (its right edge when it reads
 right to left) to byte upTo: the width of the text before upTo, in the fonts
 it has in the whole piece.

 A sign is drawn in the font of the letters before it, and the signs before
 the piece's first letter in the font of that letter: "//" before an Arabic
 word in the Arabic font. So the text before upTo is measured from the
 piece's start only when there is a letter in it. Before the first letter,
 it is the text up to and with that letter, less the same text from upTo on.

 A space can take the font of the character before it, of the next one, or
 the main font, so its width is what the text gets wider by when it is there.

 This measures the text of the piece up to a little after upTo, one to four
 times. Windows needs none of this: it tells the places in the whole piece
 (Fl_Graphics_Driver::place_in_text()).
 */
double Fl_Text_Display::bidi_advance(Bidi_Line &line, const Bidi_Piece &p, int upTo) const {
  if (upTo <= p.start) return 0;
  if (upTo >= p.end) return p.w;
  if (p.kind != BIDI_TEXT_PIECE) return p.w * (upTo - p.start) / (p.end - p.start);
  const char *s = line.str, *start = s + p.start, *end = s + p.end;
  const char *letter = bidi_skip_signs(start, end);
  const char *to = bidi_skip_marks(s + upTo, end);
  if (to >= end) return p.w;

  // Windows tells the place in the whole piece, also inside a ligature.
  int drawn = bidi_override(line, p, p.start, p.end, 0, 0);
  string_width("", 0, p.style); // sets the style's font
  // The text ends with the override's end, 3 bytes.
  double place = fl_graphics_driver->place_in_text(bidi_buf, drawn, drawn - 3 - (int)(end - to));
  if (place >= 0) return place;

  bool signsOnly = to <= letter;

  // The spaces around upTo (a piece neither starts nor ends with one), and
  // the invisible characters among them.
  const char *gap = to, *gapEnd = to;
  int before = 0, after = 0;
  while (gap > start) {
    const char *c = fl_utf8back(gap - 1, start, end);
    if (*c == ' ') before++;
    else if (!bidi_is_invisible(fl_utf8decode(c, end, NULL))) break;
    gap = c;
  }
  while (gapEnd < end) {
    int len;
    if (*gapEnd == ' ') { after++; len = 1; }
    else if (!bidi_is_invisible(fl_utf8decode(gapEnd, end, &len))) break;
    gapEnd += len;
  }
  // A joiner at its edges stays with the letter next to it, which has another
  // form without it.
  const char *rest = gapEnd;
  while (gap < gapEnd && *gap != ' ') gap += fl_utf8len1(*gap);
  while (gapEnd > gap && gapEnd[-1] != ' ') gapEnd = fl_utf8back(gapEnd - 1, gap, end);
  double spaces = 0;
  if (before + after) {
    int next = (int)(bidi_skip_letter(signsOnly ? letter : rest, end) - s);
    spaces = bidi_text_width(line, p, p.start, next, 0, 0) -
             bidi_text_width(line, p, p.start, next, (int)(gap - s), (int)(gapEnd - s));
    if (spaces < 0) spaces = 0;
    if (signsOnly) {
      spaces *= -double(after) / (before + after); // back from their end
      to = gapEnd;
    } else {
      spaces *= double(before) / (before + after);
      to = gap;
    }
  }

  double w;
  if (signsOnly) {
    int next = (int)(bidi_skip_letter(letter, end) - s);
    w = bidi_text_width(line, p, p.start, next, 0, 0) -
        bidi_text_width(line, p, (int)(to - s), next, 0, 0);
  } else {
    w = bidi_text_width(line, p, p.start, (int)(to - s), 0, 0);
  }
  w += spaces;
  return w <= 0 ? 0 : w < p.w ? w : p.w;
}

/* The byte of the visual line at x (from zero): the character there, or, for
 a cursor, the nearest place between two characters. */
int Fl_Text_Display::bidi_find(Bidi_Line &line, double x, bool cursor) const {
  if (line.nPieces == 0) return 0;
  // Outside the line: its nearest edge.
  const Bidi_Piece &first = line.pieces[0], &last = line.pieces[line.nPieces-1];
  if (x < first.x) return first.rtl() ? first.end : first.start;
  if (x >= last.x + last.w) return last.rtl() ? last.start : last.end;
  int k = 0;
  while (k < line.nPieces - 1 && x >= line.pieces[k].x + line.pieces[k].w) k++;
  const Bidi_Piece &p = line.pieces[k];
  double d = p.rtl() ? p.x + p.w - x : x - p.x; // from its logical start
  // Halve the piece down to a few characters, then go through them. Each step
  // measures the text from the piece's start, so there must not be many.
  int from = p.start;
  if (p.kind == BIDI_TEXT_PIECE) {
    for (int to = p.end; to - from > 32; ) {
      int mid = bidi_cut(line.str, from, (from + to) / 2, to, p.end);
      if (mid == from) break;
      double w = bidi_advance(line, p, mid);
      // At the very edge as below, or the answer depends on where it halves.
      if (w < d || (w == d && (cursor || !p.rtl()))) from = mid;
      else to = mid;
    }
  }
  double before = bidi_advance(line, p, from);
  for (int i = from; i < p.end; ) {
    int next = i + 1;
    if (p.kind == BIDI_TEXT_PIECE)
      next = (int)(fl_utf8_next_composed_char(line.str + i, line.str + p.end) - line.str);
    if (p.kind == BIDI_SIGN || next <= i || next > p.end) next = p.end;
    double after = bidi_advance(line, p, next);
    // A character has its left edge, and not its right one: in a piece that
    // reads right to left that is the far edge.
    if (after > d || (p.rtl() && !cursor && after == d && after > before))
      return (cursor && after - d < d - before) ? next : i;
    before = after;
    i = next;
  }
  return p.end;
}

void Fl_Text_Display::bidi_draw(Bidi_Line &line, int Y) const {
  double zero = x_of_zero();
  // The background of the whole line, then of each piece, then the text, so
  // that text over a piece's edge is not cut.
  int style = position_style(line.startPos, line.vlineLen, line.vlineLen);
  draw_string(style|BG_ONLY_MASK, text_area.x, Y, text_area.x + text_area.w, NULL, 0);
  for (int pass = BG_ONLY_MASK; pass; pass = (pass == BG_ONLY_MASK) ? TEXT_ONLY_MASK : 0) {
    for (int k = 0; k < line.nPieces; k++) {
      const Bidi_Piece &p = line.pieces[k];
      int left = int(zero + p.x), right = int(zero + p.x + p.w);
      if (pass == TEXT_ONLY_MASK && p.kind == BIDI_TAB) continue;
      // Out of view; a letter can reach over its piece's edge a little.
      if (right + mMaxsize < text_area.x || left - mMaxsize > text_area.x + text_area.w) continue;
      // each part of one full style: selection and highlight included
      for (int a = p.start, b; a < p.end; a = b) {
        style = position_style(line.startPos, line.vlineLen, a);
        b = a;
        do {
          do b++; while (b < p.end && bidi_is_continuation(line.str[b]));
        } while (b < p.end && position_style(line.startPos, line.vlineLen, b) == style);
        double da = bidi_advance(line, p, a), db = bidi_advance(line, p, b);
        int xa = int(zero + (p.rtl() ? p.x + p.w - db : p.x + da));
        int xb = int(zero + (p.rtl() ? p.x + p.w - da : p.x + db));
        if (pass == BG_ONLY_MASK) {
          draw_string(style|pass, xa, Y, xb, NULL, 0);
          continue;
        }
        const char *s = line.str + p.start;
        int n = p.end - p.start;
        if (p.kind == BIDI_TEXT_PIECE) {
          n = bidi_override(line, p, p.start, p.end, 0, 0);
          s = bidi_buf;
        }
        if (n == 0) continue;
        bool part = (a != p.start || b != p.end);
        if (part) fl_push_clip(xa, Y, xb - xa + 1, mMaxsize);
        draw_string(style|pass|(p.kind == BIDI_SIGN ? SIGN_MASK : ON_BASELINE_MASK), left, Y, right, s, n);
        if (part) fl_pop_clip();
      }
    }
  }
}

/* Where zero is on screen: the text moves left as a left-to-right paragraph
 is scrolled, and right as a right-to-left one is. */
int Fl_Text_Display::x_of_zero() const {
  return text_area.x + (mParagraphRTL ? mHorizOffset : -mHorizOffset);
}

/* Where a visual line that FLTK's own path draws begins, from zero. FLTK
 draws it from its left end. In a right-to-left paragraph a line wider than the
 text area ends at the right edge, as the lines laid out here do, so that
 scrolling reaches all of it. */
int Fl_Text_Display::fltk_line_zero(int lineStartPos, int lineLen) const {
  if (!mParagraphRTL || lineStartPos == -1) return 0;
  return min(0, text_area.w - handle_vline(GET_WIDTH, lineStartPos, lineLen, 0, 0, 0, 0, 0, 0));
}

/* The most bytes to measure in one go after a text of this many, with no byte wider
 than margin; see below. */
static double bidi_most_bytes(int measured, int margin) {
  double fit = 2e6 / margin;
  return 2.0 * measured > fit ? 2.0 * measured : fit;
}

/* Where find_x() starts to look for x in text on FLTK's own path: a byte
 shortly before it, and the width of the text up to there. find_x() measures
 all the text before each character it passes, so from the first byte a click
 far along a line of 20 KB took half a minute.

 find_x() takes the first character that ends past x, and has to find the same
 one from here. The text before a character is not always narrower than the
 text with it: a letter can get narrower when the next one joins it. So this
 stays a row's height before x, which is more than that. The signs before the
 first letter can all get narrower with that letter, whose font they take (see
 bidi_advance()), so the place is looked for on one side of it only.

 In a few rare lines the character is another one than from the first byte: a
 long run of spaces or signs further on can do the same, after a carriage
 return, U+2029 or several overrides (U+202E) inside the line or between letters
 of different scripts, and so can bytes that are not UTF-8. It is still one whose edge was at x with the
 text measured up to there.

 In even text the second guess is the right one. For other text each fourth
 step halves what is left, and so does one whose guess is not inside it: past
 its end, or before its start, when the text up to there is narrower than the
 text after it. So the steps are few in any text. A width over 2 million
 pixels overflows in Pango, and shows as 0 or as a much smaller one. So no text
 is measured that could go far past that: only as many bytes as fit in it (no
 byte is wider than a row is high, or nearly), or twice the text that was
 measured before. Many signs before the first letter are measured in such
 parts too, until x is in one of them or the letter is reached: which side of the
 letter x is on has to be known, or find_x() goes through all the text between. */
int Fl_Text_Display::bidi_find_near(const char *s, int len, int style, int x, int *width) const {
  const int margin = mMaxsize;
  int from = 0, to = len;
  int letter = (int)(bidi_skip_signs(s, s + len) - s);
  if (letter > 0 && letter < len) {
    letter = bidi_cut(s, 0, letter, len, len);
    int next = bidi_cut(s, letter, letter, len, len);
    int part = 0, w = 0;
    bool before = false; // x is before the letter
    while (part < letter && !before) {
      double most = bidi_most_bytes(part, margin);
      int cut = most < letter ? bidi_cut(s, part, int(most), letter, len) : letter;
      int last = w;
      part = cut > part ? cut : letter;
      w = int(string_width(s, part, style));
      before = w > x - margin || w < last - margin; // narrower: it overflowed
    }
    if (before) {
      to = letter;
    } else {
      w = int(string_width(s, next, style));
      if (w <= x - margin) {
        from = next;
        *width = w;
      } else {
        to = next;
      }
    }
  }
  double at = from + 64;
  for (int step = 1; to - from > 8 && x - *width > 2 * margin; step++) {
    if (step % 4 == 0 || at <= from || at >= to) at = from + (to - from) / 2;
    double most = bidi_most_bytes(from, margin);
    int mid = bidi_cut(s, from, int(at < most ? at : most), to, len);
    if (mid <= from || mid >= to) break;
    int w = int(string_width(s, mid, style));
    if (w <= x - margin && w >= *width - margin) {
      from = mid;
      *width = w;
    } else {
      to = mid;
    }
    // The next guess: a little before x, if all the text is like the text up to mid.
    at = w > 0 ? mid + double(x - margin - w) * mid / w : 0;
  }
  return from;
}

/* What to scroll into view with a cursor at x *left == *right on screen, at
 buffer position pos. In a right-to-left paragraph the cursor stands at the
 right end of the left-to-right word before it, and the word is to its left:
 one that is typed at the end of a line would grow out of view. In a
 left-to-right paragraph so does a right-to-left word, to the right. So the
 word (its piece) is shown with the cursor, when both fit. */
void Fl_Text_Display::bidi_typed_word(int pos, int *left, int *right) const {
  int visLine;
  if (!position_to_line(pos, &visLine) || mLineStarts[visLine] == -1) return;
  const Bidi_Line *line = bidi_layout(mLineStarts[visLine], vline_length(visLine));
  if (!line) return;
  for (int k = 0; k < line->nPieces; k++) {
    const Bidi_Piece &p = line->pieces[k];
    if (p.rtl() == mParagraphRTL || p.end != pos - mLineStarts[visLine]) continue;
    int l = min(*left, x_of_zero() + int(floor(p.x)));
    int r = max(*right, x_of_zero() + int(ceil(p.x + p.w)));
    if (r - l <= text_area.w) {
      *left = l;
      *right = r;
    }
    return;
  }
}

/* Whether what is drawn at X, Y is selected, for a press at a position that is.
 That position is the nearest one, and here it can be far from the pointer: past
 the edge of a line it is that edge, which can be the start of its first word.
 There the background is the line end's. In a left-to-right paragraph a line
 on FLTK's own path needs no more than the position. */
bool Fl_Text_Display::bidi_on_selection(int X, int Y) const {
  int visLine = min(max((Y - text_area.y) / mMaxsize, 0), mNVisibleLines - 1);
  int start = mLineStarts[visLine], len = vline_length(visLine);
  const Bidi_Line *line = (start == -1) ? NULL : bidi_layout(start, len);
  if (start == -1 || (!line && !mParagraphRTL)) return true;
  double left = 0, right = 0; // from zero; an empty line has no text
  if (!line) {
    left = fltk_line_zero(start, len);
    right = left + measure_vline(visLine);
  } else if (line->nPieces) {
    const Bidi_Piece &last = line->pieces[line->nPieces - 1];
    left = line->pieces[0].x;
    right = last.x + last.w;
  }
  int x = X - x_of_zero();
  int at = (x >= left && x < right) ? xy_to_position(X, Y, CHARACTER_POS) : start + len;
  return mBuffer->primary_selection()->includes(at) != 0;
}

/* handle_vline() for a line that is laid out here, or false for a line on
 FLTK's own path. x is what handle_vline() gets as rightClip. */
bool Fl_Text_Display::bidi_handle_vline(int mode, int lineStartPos, int lineLen,
                                        int Y, int x, int *ret) const {
  Bidi_Line *layout = bidi_layout(lineStartPos, lineLen);
  if (!layout) return false;
  Bidi_Line &line = *layout;
  switch (mode) {
    case DRAW_LINE:
      bidi_draw(line, Y);
      *ret = lineStartPos + lineLen;
      break;
    case GET_WIDTH:
      // all of it, or its left end could not be scrolled to
      *ret = mParagraphRTL ? int(ceil(line.width)) : int(line.width);
      break;
    case FIND_INDEX_FROM_ZERO:
      // Up and Down: the place nearest to x. (FLTK takes the character there,
      // which stands to the right of its place when it reads right to left.)
      *ret = lineStartPos + bidi_find(line, x, true);
      break;
    default: // FIND_INDEX, FIND_CURSOR_INDEX
      *ret = lineStartPos + bidi_find(line, x - x_of_zero(),
                                      mode == FIND_CURSOR_INDEX);
  }
  return true;
}

/* The piece whose edge or inside the cursor stands at: the one that holds the
 character at byte off, or, with after and at the line's end, the character
 before it. -1 in an empty line. */
static int bidi_piece_at(const Fl_Text_Display::Bidi_Line &line, int off, bool after) {
  if (off == line.len) after = true;
  if (off == 0) after = false;
  for (int k = 0; k < line.nPieces; k++) {
    const Fl_Text_Display::Bidi_Piece &p = line.pieces[k];
    if (after ? p.start < off && off <= p.end : p.start <= off && off < p.end) return k;
  }
  return -1;
}

/* The x, from zero, of byte off of a piece, rounded as bidi_draw() does, also
 left of zero. */
int Fl_Text_Display::bidi_place_x(Bidi_Line &line, const Bidi_Piece &p, int off) const {
  double a = bidi_advance(line, p, off);
  return int(floor(p.rtl() ? p.x + p.w - a : p.x + a));
}

/*
 The cursor's x, from zero, at buffer position pos in the visual line of
 lineLen bytes at lineStartPos. Returns false when FLTK's own path draws that
 line. The cursor sits at the leading edge of the character at pos, or, with
 after and at the line's end, at the trailing edge of the one before it.
 */
bool Fl_Text_Display::bidi_x(int lineStartPos, int lineLen, int pos, int *x, bool after) const {
  Bidi_Line *layout = bidi_layout(lineStartPos, lineLen);
  if (!layout) return false;
  Bidi_Line &line = *layout;
  int off = min(max(pos - lineStartPos, 0), line.len);
  int k = bidi_piece_at(line, off, after);
  if (k < 0) *x = mParagraphRTL ? text_area.w : 0; // an empty line: its start edge
  else *x = bidi_place_x(line, line.pieces[k], off);
  return true;
}

/* The cursor's x, from zero, for Up and Down. */
int Fl_Text_Display::cursor_x_from_zero(int lineStartPos, int pos) const {
  int x, start, end;
  // line_end() can scan a very long line: only for a line laid out here
  if (bidi_line_bounds(lineStartPos, &start, &end) &&
      bidi_x(lineStartPos, line_end(lineStartPos, true) - lineStartPos, pos, &x, mCursorAfter != 0))
    return x;
  int zero = mParagraphRTL ? fltk_line_zero(lineStartPos, line_end(lineStartPos, true) - lineStartPos) : 0;
  return zero + handle_vline(GET_PREFIX_WIDTH, lineStartPos, pos - lineStartPos,
                             0, 0, 0, 0, 0, INT_MAX);
}

//
// The cursor by screen order (FerrisPad T0229)
// --------------------------------------------
// Left always goes left on screen and Right right, over one visible character
// at a time. A step crosses one character of a piece and leaves the cursor at
// that character's far edge: at its end when the step went the way the
// character reads, at its start otherwise. So where two directions meet, and a
// position has two places on screen, the cursor stays next to the character it
// crossed. mCursorAfter remembers it, and nothing else does: insert_position()
// with another position and every edit clear it, and typing, Backspace, Undo and
// Redo set it (next to the character before the cursor). Delete keeps the cursor's place.
//
// At a row's edge the cursor goes to the next row, or to the one before: in a
// line that reads right to left the next one is what comes after the left
// edge. Every other line, and every row that FLTK draws on its own path,
// keeps FLTK's order of the file inside it.
//

/* A place of the cursor: at the character at pos, or after the one before it,
 in the visual line of len bytes at row. */
struct Fl_Text_Display::Bidi_Place {
  int row, len;
  int pos;
  bool after;
  // The row's line, once next_row() has asked for it: line_goes_left(), which
  // looks at every line with no letter around that one.
  bool known, left, neutral;
};

static bool bidi_is_lam(unsigned c) { return c == 0x0644; }

/* An alef that is always drawn in one shape with a lam before it. */
static bool bidi_is_alef(unsigned c) {
  return c == 0x0622 || c == 0x0623 || c == 0x0625 || c == 0x0627;
}

/* The byte after the visible character at byte i of s: FLTK's composed
 character with its marks, or a lam with its alef. */
static int bidi_next_character(const char *s, int i, int end) {
  const char *e = s + end, *next = fl_utf8_next_composed_char(s + i, e);
  if (next <= s + i || next > e) next = e;
  int len;
  if (bidi_is_lam(fl_utf8decode(s + i, e, &len))) {
    const char *a = s + i + len;
    unsigned c = 0;
    while (a < e && bidi_is_mark(c = fl_utf8decode(a, e, &len)) && !bidi_is_invisible(c)) a += len;
    if (a < e && bidi_is_alef(c)) next = a + len;
  }
  return (int)(bidi_skip_marks(next, e) - s);
}

/* Whether a visible character surely begins at byte i, whatever is before. */
static bool bidi_begins_character(const char *s, int start, int i, int end) {
  if (i <= start) return true;
  unsigned c = fl_utf8decode(s + i, s + end, NULL);
  if (bidi_is_mark(c) || c == 0x20E3 || (c >= 0x1F1E6 && c <= 0x1F1FF) ||
      (c >= 0x1F3FB && c <= 0x1F3FF) || (c >= 0xE0020 && c <= 0xE007F))
    return false;
  const char *before = fl_utf8back(s + i - 1, s + start, s + end);
  unsigned b = fl_utf8decode(before, s + end, NULL);
  if (b == 0x200D) return false;
  if (!bidi_is_alef(c)) return true;
  while (before > s + start && bidi_is_mark(b) && !bidi_is_invisible(b)) {
    before = fl_utf8back(before - 1, s + start, s + end);
    b = fl_utf8decode(before, s + end, NULL);
  }
  return !bidi_is_lam(b);
}

/* The first byte of the visible character before byte i of s: always one that
 bidi_next_character() stops at too. */
static int bidi_previous_character(const char *s, int start, int i, int end) {
  int at = i;
  do {
    at = (int)(fl_utf8back(s + at - 1, s + start, s + end) - s);
  } while (!bidi_begins_character(s, start, at, end));
  for (int next; (next = bidi_next_character(s, at, end)) < i; ) at = next;
  return at;
}

/* Whether c gives a line no direction: a sign, or a digit of any script here. */
static bool bidi_is_neutral(unsigned c) {
  return bidi_is_sign(c) || (c >= 0x0660 && c <= 0x066C) || (c >= 0x06F0 && c <= 0x06F9);
}

/* Whether a word begins at pos, by FLTK's idea of a word. */
static bool bidi_word_begins(const Fl_Text_Buffer *buffer, int pos) {
  if (buffer->is_word_separator(pos)) return false;
  while (pos > 0) {
    pos = buffer->prev_char(pos);
    if (!bidi_is_mark(buffer->char_at(pos))) return buffer->is_word_separator(pos);
  }
  return true;
}

/* The start and the length of the visual line that shows the cursor at pos. */
int Fl_Text_Display::row_of(int pos, int *len) const {
  int line, start = -1;
  if (position_to_line(pos, &line)) start = mLineStarts[line];
  if (start == -1) start = line_start(pos);
  *len = line_end(start, true) - start;
  return start;
}

/* Whether a row's end is the next row's start, where the cursor shows: it was
 wrapped inside a word. (wrap_uses_character() does not tell: it says no for a
 space that ends the text, and that one stays in this row.) */
bool Fl_Text_Display::row_is_cut(int start, int len) const {
  int next;
  return mContinuousWrap && start + len < mBuffer->length() && row_of(start + len, &next) != start;
}

/* The direction of the logical line around pos: 1 right to left, 0 left to
 right, -1 when no letter in it tells; then, and with 1, also its bounds.
 A line over BIDI_MAX_LINE counts as left to right: FLTK draws it. */
int Fl_Text_Display::line_direction(int pos, int *start, int *end) const {
  if (bidi_line_bounds(pos, start, end)) {
    if (mParagraphRTL) return 1;
    int len = *end - *start;
    if (len > 0 && mBuffer->byte_at(*end - 1) == '\r') len--;
    char *text = mBuffer->text_range(*start, *start + len);
    int *runs = (int*)malloc(sizeof(int) * 3 * (len + 1));
    int n = (text && runs) ? bidi_hook_(text, len, 0, len, 0, runs, len) : 0;
    // Only a right-to-left paragraph has nothing at level 0.
    bool ltr = false, rtl = false;
    for (int i = 0; i < n && n <= len; i++) {
      if (runs[3*i+2] == 0) ltr = true;
      else if (runs[3*i+2] & 1) rtl = true;
    }
    free(runs);
    free(text);
    if (rtl && !ltr) return 1;
  }
  int s = pos, e = pos, length = mBuffer->length();
  while (e < length && mBuffer->byte_at(e) != '\n') {
    if (e - pos >= BIDI_MAX_LINE || !bidi_is_neutral(mBuffer->char_at(e))) return 0;
    do e++; while (e < length && bidi_is_continuation(mBuffer->byte_at(e)));
  }
  while (s > 0 && mBuffer->byte_at(s - 1) != '\n') {
    do s--; while (s > 0 && bidi_is_continuation(mBuffer->byte_at(s)));
    if (pos - s >= BIDI_MAX_LINE || !bidi_is_neutral(mBuffer->char_at(s))) return 0;
  }
  *start = s;
  *end = e;
  return -1;
}

/* Whether the line around pos goes on after its left edge: it reads right to
 left. A line with no letter (an empty one, a number) does so when the lines
 with letters above and below it do: *neutral then tells that this answer goes
 for the next line with no letter too. */
bool Fl_Text_Display::line_goes_left(int pos, bool *neutral) const {
  int start, end, a, b;
  int d = line_direction(pos, &start, &end);
  if (neutral) *neutral = d < 0;
  if (d >= 0) return d != 0;
  bool found = false;
  for (int p = start; p > 0; p = a) {
    if (start - p >= BIDI_MAX_LINE || (d = line_direction(p - 1, &a, &b)) == 0) return false;
    if (d > 0) { found = true; break; }
  }
  for (int p = end; p < mBuffer->length(); p = b) {
    if (p - end >= BIDI_MAX_LINE || (d = line_direction(p + 1, &a, &b)) == 0) return false;
    if (d > 0) { found = true; break; }
  }
  return found;
}

/* Whether a move of FLTK's own from one position to the other has to go by
 screen order instead: it touches a line that may be laid out here, or leaves
 one that goes left. */
bool Fl_Text_Display::bidi_between(int from, int to) const {
  int start, end, last = max(from, to);
  for (int p = min(from, to); ; p++) {
    if (bidi_line_bounds(p, &start, &end)) return true;
    while (p < last && mBuffer->byte_at(p) != '\n') p++;
    if (p >= last) break;
  }
  return line_goes_left(from);
}

/* Moves the place over one character of its row, to the left (dir -1) or to
 the right (1). Returns false at the row's edge. line is the row's layout, or
 NULL when FLTK draws it. */
bool Fl_Text_Display::step_in_row(const Bidi_Line *line, Bidi_Place &at, int dir) const {
  if (!line) {
    int next = dir < 0 ? mBuffer->prev_char_clipped(at.pos) : mBuffer->next_char(at.pos);
    int end = mBuffer->cursor_align(at.row + at.len);
    if (dir < 0 ? at.pos <= at.row : at.pos >= end || (next >= end && row_is_cut(at.row, at.len)))
      return false;
    at.pos = max(next, at.row);
    at.after = false;
    return true;
  }
  int off = min(at.pos - at.row, line->len);
  int k = bidi_piece_at(*line, off, at.after);
  if (k < 0) return false;
  const Bidi_Piece *p = &line->pieces[k];
  bool forward = (dir < 0) == (p->rtl() != 0);
  if (off == (forward ? p->end : p->start)) {
    k += dir;
    if (k < 0 || k >= line->nPieces) return false;
    p = &line->pieces[k];
    forward = (dir < 0) == (p->rtl() != 0);
    off = forward ? p->start : p->end;
  }
  off = forward ? bidi_next_character(line->str, off, p->end)
                : bidi_previous_character(line->str, p->start, off, p->end);
  if (forward && off == line->len && row_is_cut(at.row, at.len)) {
    // That position shows in the next row: take the one of the character on
    // the other side of this place.
    k += dir;
    if (k < 0 || k >= line->nPieces) return false;
    p = &line->pieces[k];
    forward = (dir < 0) != (p->rtl() != 0);
    off = forward ? p->end : p->start;
  }
  at.pos = at.row + off;
  at.after = forward;
  return true;
}

/* Puts the place at the row's left edge (dir 1: from there a step goes right)
 or at its right edge (dir -1). */
void Fl_Text_Display::row_edge(const Bidi_Line *line, Bidi_Place &at, int dir) const {
  at.pos = at.row;
  at.after = false;
  if (!line) {
    if (dir < 0) at.pos += at.len; // of a cut row: the next row's start
    return;
  }
  if (line->nPieces == 0) return;
  const Bidi_Piece &p = line->pieces[dir > 0 ? 0 : line->nPieces - 1];
  at.after = (dir > 0) == (p.rtl() != 0);
  at.pos += at.after ? p.end : p.start;
  if (at.after && p.end == line->len && row_is_cut(at.row, at.len) && !step_in_row(line, at, dir)) {
    at.pos = at.row;
    at.after = false;
  }
}

/* The place's x, from zero. In a row that FLTK draws, where each step moves the
 cursor to another position, that position is enough to tell two places. */
int Fl_Text_Display::line_x(Bidi_Line *line, const Bidi_Place &at) const {
  if (!line) return at.pos;
  int off = min(at.pos - at.row, line->len);
  int k = bidi_piece_at(*line, off, at.after);
  return k < 0 ? 0 : bidi_place_x(*line, line->pieces[k], off);
}

/* Whether a word begins at this place on screen. The place then becomes the
 word's start. */
bool Fl_Text_Display::at_word(const Bidi_Line *line, Bidi_Place &at) const {
  if (!line) return bidi_word_begins(mBuffer, at.pos);
  int off = min(at.pos - at.row, line->len);
  int k = bidi_piece_at(*line, off, at.after);
  if (k < 0) return false;
  const Bidi_Piece &p = line->pieces[k];
  int word = -1;
  if (off < p.end && bidi_word_begins(mBuffer, at.row + off)) word = off;
  // the character on the other side, in the next piece
  if (word < 0 && k > 0 && off == (p.rtl() ? p.end : p.start) && line->pieces[k-1].rtl())
    word = line->pieces[k-1].start;
  else if (word < 0 && k + 1 < line->nPieces && off == (p.rtl() ? p.start : p.end) &&
           !line->pieces[k+1].rtl())
    word = line->pieces[k+1].start;
  if (word < 0 || !bidi_word_begins(mBuffer, at.row + word)) return false;
  at.pos = at.row + word;
  at.after = false;
  return true;
}

/* Goes to the row that follows the left (dir -1) or the right edge of this
 one. Then *inward is the way from the
 edge where the cursor enters it, and *turned tells that the new row reads the
 other way. Returns 1, 0 at an end of the text, or -1 when FLTK's table of the
 rows does not lead to another one. */
int Fl_Text_Display::next_row(Bidi_Place &at, int dir, int *inward, bool *turned) {
  if (!at.known) at.left = line_goes_left(at.row, &at.neutral);
  bool left = at.left, forward = (dir < 0) == left;
  if (forward ? at.row + at.len >= mBuffer->length() : at.row == 0) return 0;
  int len, next = forward ? skip_lines(at.row, 1, true)
                          : row_of(mBuffer->prev_char_clipped(at.row), &len);
  if (forward ? next <= at.row : next >= at.row) return -1;
  bool newLine = mBuffer->byte_at(max(next, at.row) - 1) == '\n';
  bool nextLeft = left, neutral = at.neutral;
  // From a line with no letter to another one the answer stays the same.
  int start, end;
  if (newLine && !(at.neutral && line_direction(next, &start, &end) < 0))
    nextLeft = line_goes_left(next, &neutral);
  *turned = nextLeft != left;
  // forward from its start edge, back from its end
  *inward = (forward != nextLeft) ? 1 : -1;
  at.row = next;
  at.len = line_end(next, true) - next;
  at.known = true;
  at.left = nextLeft;
  at.neutral = neutral;
  return 1;
}

/* Moves the cursor to pos: to the character there, or after the one before. */
void Fl_Text_Display::place_cursor(int pos, bool after) {
  insert_position(pos);
  if ((mCursorAfter != 0) == after) return;
  mCursorAfter = after;
  mCursorPreferredXPos = NO_PREFERRED_X; // another place on screen: Up and Down go on from it
  redisplay_range(mBuffer->prev_char_clipped(mCursorPos), mBuffer->next_char(mCursorPos));
}

/* When the cursor's position has two places on screen, takes the one nearer
 to x (from zero). */
void Fl_Text_Display::place_cursor_near(int x) {
  int start, end, len, before, after;
  if (!bidi_line_bounds(mCursorPos, &start, &end)) return;
  int row = row_of(mCursorPos, &len);
  if (bidi_x(row, len, mCursorPos, &before) && bidi_x(row, len, mCursorPos, &after, true))
    place_cursor(mCursorPos, abs(x - after) < abs(x - before));
}

/* Deletes the selection. The cursor is then next to the character before it, as
 after typing. With stay it keeps its place on screen instead: next to the
 character it was next to or, when that one is deleted, to the one that comes
 in its place. */
void Fl_Text_Display::delete_selection(bool stay) {
  int start, end, len, x, y;
  if (!mBuffer->selection_position(&start, &end)) return;
  bool after = true;
  if (stay && (mCursorPos == start || mCursorPos == end)) {
    int row = row_of(mCursorPos, &len);
    if (bidi_x(row, len, mCursorPos, &x) && bidi_x(row, len, mCursorPos, &y, true) && x != y)
      after = mCursorAfter != 0;
    else // next to two characters: the one that is not deleted
      after = mCursorPos == start;
  }
  insert_position(start);
  mBuffer->remove_selection();
  place_cursor(start, after);
}

/* Whether the text from start to end has its end further left on screen. */
bool Fl_Text_Display::ends_on_the_left(int start, int end) const {
  int from, to, len, a, b;
  if (bidi_line_bounds(start, &from, &to) && end <= to) {
    int row = row_of(start, &len);
    if (end <= row + len && bidi_x(row, len, start, &a) && bidi_x(row, len, end, &b, true))
      return b < a;
  }
  return line_goes_left(start);
}

/* FLTK's own move from this position, forward or back in the text. */
int Fl_Text_Display::move_in_text(int from, bool forward, bool word) {
  insert_position(from);
  if (word) forward ? next_word() : previous_word();
  else forward ? move_right() : move_left();
  return mCursorPos != from;
}

/*
 Moves the cursor to the left (dir -1) or to the right (1) on screen, by one
 visible character or to the next place where a word begins. Returns 0 when it
 cannot move.
 */
int Fl_Text_Display::move_on_screen(int dir, bool word) {
  if (!mBuffer) return 0;
  // FLTK's own move first: with no right-to-left text near, it is the answer.
  int from = mCursorPos;
  bool after = mCursorAfter != 0;
  int moved = move_in_text(from, dir > 0, word);
  if (!bidi_between(from, mCursorPos)) return moved;
  place_cursor(from, after);

  Bidi_Place at;
  at.row = row_of(from, &at.len);
  at.pos = from;
  at.after = after;
  at.known = false;
  Bidi_Line *line = bidi_layout(at.row, at.len);
  int x = line_x(line, at); // in the first row
  for (;;) {
    while (step_in_row(line, at, dir)) {
      if (word && !at_word(line, at)) continue;
      // not to a place at the same x: a character without a width
      if (line_x(line, at) == x) continue;
      place_cursor(at.pos, at.after);
      return 1;
    }
    int inward;
    bool turned;
    int row = at.row, more = next_row(at, dir, &inward, &turned);
    if (more == 0) {
      if (!word) return 0;
      row_edge(line, at, -dir); // the text's end: no word further on
      if (line_x(line, at) == x) return 0;
      place_cursor(at.pos, at.after);
      return 1;
    }
    x = INT_MIN;
    line = bidi_layout(at.row, at.len);
    row_edge(line, at, inward);
    // Never held up in a row: if this position still shows in the old one, on
    // in the text, the way this edge leads.
    if (more < 0 || row_of(at.pos, &inward) == row)
      return move_in_text(from, (dir < 0) == line_goes_left(from), word);
    // Where the direction turns, this key would only lead back.
    if (!word || turned || at_word(line, at)) {
      place_cursor(at.pos, at.after);
      return 1;
    }
  }
}
