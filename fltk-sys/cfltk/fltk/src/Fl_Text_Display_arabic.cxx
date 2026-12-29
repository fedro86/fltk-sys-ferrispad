//
// Rows with room for Arabic letters in Fl_Text_Display, for FerrisPad's fork of
// fltk-sys.
//
// *** THIS FILE IS NOT PART OF FLTK 1.4.5. ***
// Added by FerrisPad (https://github.com/fedro86/ferrispad) on 2026-12-28. It is
// under the same license as FLTK, see the file "COPYING". Source of the changed
// library: https://github.com/fedro86/fltk-sys-ferrispad
//
// Fl_Text_Display.cxx includes this file at its end, so no build file lists it.
//
// All rows of a text display have one height, mMaxsize: what its fonts need. On
// Linux most of them have no Arabic letters. Pango takes those from another
// font, whose letters, dots and vowel marks reach lower or higher than the row:
// the next one cut them. So:
//
//   The rows are as high as the letters in the buffer need, each one measured
//   with its own vowel marks.
//
// All letters share a least height, that of some words, since a Nastaliq font
// draws a long word like stairs. With such rows all text is drawn on one
// baseline (draw_string()). Without an Arabic letter nothing changes.
//
// The display counts how often each letter occurs, by the form it takes in its
// word and by its marks. An edit changes the counts of the word it is in, so it
// never looks through the buffer.
//
// Each letter is also measured as it was when it was typed: without the next
// letter, and with its first marks only. So going on with a word never makes the
// rows lower, and a file has the same rows however it was written.
//
// When the rows change by an edit, the cursor's row stays where it is on screen,
// as near as whole rows allow.
//

#include <config.h>

#if USE_PANGO

#include "Fl_Small_Map.H"

/* A letter: its code, above it 2 bits for its form (joined to the one before,
 to the one after), above those 12 bits for each of its first 3 marks. */
typedef unsigned long long Arabic_Letter;

struct Fl_Text_Display::Arabic {
  Fl_Small_Map counts; // how often each letter occurs; 0 when it is gone
  int letters;         // how many different ones do
  Arabic() : letters(0) {}
};

/* More different letters than any language has. The rest of a file made to have
 more is not measured. */
static const int ARABIC_MAX_LETTERS = 4096;

static bool arabic_is(unsigned c) { // not U+061C, an invisible control
  return (c >= 0x0600 && c <= 0x06FF && c != 0x061C) || (c >= 0x0750 && c <= 0x077F) || (c >= 0x0870 && c <= 0x08FF) ||
         (c >= 0xFB50 && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFC);
}

static bool arabic_is_mark(unsigned c) {
  return (c >= 0x0610 && c <= 0x061A) || (c >= 0x064B && c <= 0x065F) || c == 0x0670 ||
         (c >= 0x06D6 && c <= 0x06DC) || (c >= 0x06DF && c <= 0x06E4) || c == 0x06E7 || c == 0x06E8 ||
         (c >= 0x06EA && c <= 0x06ED) || (c >= 0x0898 && c <= 0x089F) || (c >= 0x08CA && c <= 0x08FF);
}

/* Whether a letter joins the ones next to it: 0 no, 1 the one before, 2 both. */
static int arabic_joins(unsigned c) {
  if (c < 0x0620 || c == 0x0621 || (c >= 0x0660 && c <= 0x066D) || c == 0x0674 || c == 0x06D4 ||
      c == 0x06DD || c == 0x06DE || c == 0x06E9 || (c >= 0x06F0 && c <= 0x06F9) || c == 0x06FD ||
      c == 0x06FE || c >= 0xFB50)
    return 0;
  if ((c >= 0x0622 && c <= 0x0625) || c == 0x0627 || c == 0x0629 || (c >= 0x062F && c <= 0x0632) ||
      c == 0x0648 || (c >= 0x0671 && c <= 0x0677) || (c >= 0x0688 && c <= 0x0699) || c == 0x06C0 ||
      (c >= 0x06C3 && c <= 0x06CB) || c == 0x06CD || c == 0x06CF || c == 0x06D2 || c == 0x06D3 ||
      c == 0x06D5 || c == 0x06EE || c == 0x06EF || (c >= 0x0759 && c <= 0x075B) || c == 0x076B ||
      c == 0x076C || c == 0x0771 || c == 0x0773 || c == 0x0774 || c == 0x0778 || c == 0x0779 ||
      (c >= 0x0870 && c <= 0x0882) || (c >= 0x08AA && c <= 0x08AC) || c == 0x08AE || c == 0x08B1 ||
      c == 0x08B2 || c == 0x08B9)
    return 1;
  return 2;
}

/* Adds step to the counts of the letters in a text that comes in pieces. The
 text begins and ends between two words, and no piece ends inside a character. */
class Arabic_Counter {
  Fl_Small_Map &mCounts;
  int &mLetters;
  const int mStep;
  unsigned mLetter;  // the last one, 0 for none; it counts when the next one is known
  int mForm, mMarks;
  Arabic_Letter mMarkBits;
  void next(unsigned c) {
    bool joined = c && mLetter && arabic_joins(mLetter) == 2 && arabic_joins(c);
    if (mLetter) {
      Arabic_Letter key = mLetter | (Arabic_Letter)(mForm | (joined ? 2 : 0)) << 16 | mMarkBits << 18;
      int *count = mCounts.find(key);
      if (!count && mStep > 0 && mCounts.used() < ARABIC_MAX_LETTERS) {
        mCounts.add(key, 0);
        count = mCounts.find(key);
      }
      if (count) {
        int was = *count;
        *count += mStep;
        if (!was) mLetters++;
        if (!*count) mLetters--;
        if (!was || !*count) changed = true;
      }
    }
    mLetter = c;
    mForm = joined ? 1 : 0;
    mMarks = 0;
    mMarkBits = 0;
  }
public:
  bool changed;  // a letter came that was not there, or the last of its kind went
  Arabic_Counter(Fl_Small_Map &counts, int &letters, int step)
    : mCounts(counts), mLetters(letters), mStep(step), mLetter(0), mForm(0), mMarks(0), mMarkBits(0), changed(false) {}
  void text(const char *s, int n) {
    const char *end = s + n, *block = s;
    for (; s < end; s++) {
      if (!mLetter && s >= block) {
        // 32 bytes at a time, which the compiler can compare at once: most files
        // have no first byte of an Arabic letter
        while (end - s >= 32) {
          unsigned char found = 0;
          for (int i = 0; i < 32; i++) {
            unsigned char b = (unsigned char)s[i];
            found |= (unsigned char)(b - 0xD8) <= 0xDD - 0xD8 || b == 0xE0 || b == 0xEF;
          }
          if (found) break;
          s += 32;
        }
        if (s == end) break;
        block = end - s > 32 ? s + 32 : end;
      }
      unsigned b = (unsigned char)*s;
      if (b < 0xD8 && (!mLetter || (b & 0xC0) == 0x80)) continue;
      unsigned c = 0;
      if (b >= 0xD8 && b <= 0xDD && s + 1 < end)
        c = (b & 0x1F) << 6 | (s[1] & 0x3F);
      else if ((b == 0xE0 || b == 0xEF) && s + 2 < end)
        c = (b & 0x0F) << 12 | (s[1] & 0x3F) << 6 | (s[2] & 0x3F);
      if (!arabic_is(c)) {
        if (mLetter) next(0);
      } else if (mLetter && arabic_is_mark(c)) {
        if (mMarks < 3) mMarkBits |= (Arabic_Letter)c << 12 * mMarks++;
      } else
        next(c);
    }
  }
  /* The bytes start..end of a buffer, whose gap can cut them in two. */
  void text(const Fl_Text_Buffer *buffer, int start, int end) {
    while (start < end) {
      // as far as the text goes on in one piece
      int n = end - start;
      if (buffer->address(end - 1) != buffer->address(start) + (n - 1)) {
        int low = 1, high = n; // the first low bytes are in one piece, high are not
        while (high - low > 1) {
          int mid = low + (high - low) / 2;
          if (buffer->address(start + mid - 1) == buffer->address(start) + (mid - 1)) low = mid;
          else high = mid;
        }
        n = low;
      }
      text(buffer->address(start), n);
      start += n;
    }
  }
  void end() { next(0); }
};

/* A letter as text: with none of its marks, the first one and so on, each time
 without the next letter and, if it joins one, with it. A joiner next to a letter
 gives it its form. */
static const char *arabic_text(Arabic_Letter letter, char *text) {
  char *t = text;
  for (int marks = 0; marks == 0 || (marks <= 3 && letter >> (6 + 12 * marks)); marks++)
    for (int next = 0; next <= (int)(letter >> 17 & 1); next++) {
      if (t > text) *t++ = ' ';
      if (letter >> 16 & 1) t += fl_utf8encode(0x200D, t);
      t += fl_utf8encode((unsigned)(letter & 0xFFFF), t);
      for (int m = 0; m < marks; m++) t += fl_utf8encode((unsigned)(letter >> (18 + 12 * m) & 0xFFF), t);
      if (next) t += fl_utf8encode(0x200D, t);
    }
  *t = 0;
  return text;
}

#endif // USE_PANGO

/* Whether the rows have to hold Arabic letters. */
int Fl_Text_Display::arabic_letters() const {
#if USE_PANGO
  return mArabic || (mSameRows && mSameRows->mArabic);
#else
  return 0;
#endif
}

/* Forgets the letters, when the buffer goes. */
void Fl_Text_Display::arabic_clear() {
#if USE_PANGO
  if (mArabic && mSameRows) mSameRows->display_needs_recalc();
  delete mArabic;
#endif
  mArabic = NULL;
}

/* Keeps the counts up to date: nInserted bytes are new at pos, and the nDeleted
 bytes of deletedText are gone from there. */
void Fl_Text_Display::arabic_modified(int pos, int nInserted, int nDeleted, const char *deletedText) {
#if USE_PANGO
  if ((!nInserted && !nDeleted) || mKeepRow < 0) return;
  mKeepRow = 1;
  // the word around the edit: a letter's form depends on the ones next to it.
  // Not by prev_char(), which steps over all that a joiner holds together.
  int start = pos, end = pos + nInserted;
  while (start > 0 && arabic_is(mBuffer->char_at(mBuffer->utf8_align(start - 1))))
    start = mBuffer->utf8_align(start - 1);
  while (end < mBuffer->length() && arabic_is(mBuffer->char_at(end))) end += fl_utf8len1(mBuffer->byte_at(end));
  bool had = mArabic != NULL;
  if (!had) mArabic = new Arabic;
  Arabic_Counter now(mArabic->counts, mArabic->letters, 1), before(mArabic->counts, mArabic->letters, -1);
  now.text(mBuffer, start, end);
  now.end();
  if (had) {
    before.text(mBuffer, start, pos);
    if (deletedText) before.text(deletedText, nDeleted);
    before.text(mBuffer, pos + nInserted, end);
    before.end();
  }
  if (!mArabic->letters) {
    delete mArabic;
    mArabic = NULL;
  }
  if ((now.changed || before.changed) && mSameRows) mSameRows->display_needs_recalc();
#else
  (void)pos; (void)nInserted; (void)nDeleted; (void)deletedText;
#endif
}

/* Adds the room to mMaxsize, for the display's fonts and their sizes. */
void Fl_Text_Display::arabic_rows() {
  mRoomAbove = mRoomBelow = 0;
#if USE_PANGO
  if (!arabic_letters()) return;
  // The letters that reach lowest and highest, and long words.
  static const char *words =
    "\u064A \u0649 \u0645 \u062C \u062D \u0639 \u0642 \u0646 \u0686 \u0698 \u067E "
    "\u0625\u0644\u064A \u0628\u064A \u062D\u062C \u0645\u0639 "
    "\u0644\u0623 \u0622 \u0623 \u0637 \u0643 \u06AF \u0644\u0643 \u06AF\u0644 "
    "\u0641\u0633\u064A\u0643\u0641\u064A\u0643\u0647\u0645 "
    "\u0627\u0644\u0645\u0633\u062A\u0634\u0641\u064A\u0627\u062A "
    "\u0627\u0644\u0645\u062A\u062E\u0635\u0635\u064A\u0646 \u0686\u06AF\u0648\u0646\u06AF\u06CC";
  Fl_Font font = fl_font();
  Fl_Fontsize size = fl_size();
  for (int i = -1; i < mNStyles; i++) {
    Fl_Font f = i < 0 ? textfont() : mStyleTable[i].font;
    Fl_Fontsize s = i < 0 ? textsize() : mStyleTable[i].size;
    bool known = i >= 0 && f == textfont() && s == textsize();
    for (int k = 0; k < i && !known; k++) known = f == mStyleTable[k].font && s == mStyleTable[k].size;
    if (known) continue;
    fl_font(f, s);
    int above, below;
    fl_graphics_driver->text_ink(words, above, below);
    const Fl_Text_Display *displays[2] = { this, mSameRows };
    for (int d = 0; d < 2; d++) {
      if (!displays[d] || !displays[d]->mArabic) continue;
      const Fl_Small_Map &counts = displays[d]->mArabic->counts;
      for (int l = 0; l < counts.size(); l++) {
        if (!counts.entry(l).value) continue;
        char text[128];
        int a, b;
        fl_graphics_driver->text_ink(arabic_text(counts.entry(l).key, text), a, b);
        above = max(above, a);
        below = max(below, b);
      }
    }
    mRoomAbove = max(mRoomAbove, above - (mMaxsize - fl_descent()));
    mRoomBelow = max(mRoomBelow, below - fl_descent());
  }
  fl_font(font, size);
  mMaxsize += mRoomAbove + mRoomBelow;
#endif
}

/* The cursor's row on screen, before the rows can change, or -1 when it is out of
 view or no edit came. */
int Fl_Text_Display::arabic_cursor_row() {
  bool edited = mKeepRow != 0;
  mKeepRow = 0;
  // The other one was edited: it comes first, and says what both show.
  if (mSameRows && mSameRows->mKeepRow) mSameRows->recalc_display();
  int row;
  return edited && mTopLineNumHint == mTopLineNum && position_to_line(mCursorPos, &row) ? row : -1;
}

/* Puts that row back where it was on screen, when the rows are not rowHeight high
 any more. */
void Fl_Text_Display::arabic_keep_row(int row, int rowHeight) {
  if (row < 0 || rowHeight == mMaxsize) return;
  // What rounding to a row leaves out does not add up over the next changes.
  if (row * rowHeight != mKeptY) mWantedY = row * rowHeight;
  int newRow = (mWantedY + mMaxsize / 2) / mMaxsize;
  scroll_(mTopLineNum + row - newRow, mHorizOffset);
  mKeptY = position_to_line(mCursorPos, &newRow) ? newRow * mMaxsize : -1;
}

void Fl_Text_Display::same_rows_as(Fl_Text_Display *other) {
  if (other == mSameRows || other == this) return;
  Fl_Text_Display *was = mSameRows;
  mSameRows = NULL;
  if (was) {
    was->same_rows_as(NULL);
    was->display_needs_recalc();
  }
  if (other) {
    other->same_rows_as(NULL);
    mSameRows = other;
    other->mSameRows = this;
    other->display_needs_recalc();
  }
  display_needs_recalc();
}
