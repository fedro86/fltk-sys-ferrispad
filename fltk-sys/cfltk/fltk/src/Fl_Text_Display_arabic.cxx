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
// font, whose letters and dots reach lower than the row: the next one cut them.
// So a display whose buffer holds an Arabic letter gets higher rows. The room is
// what the letters' ink needs (Fl_Graphics_Driver::arabic_ink()), above and below
// what was there, and more of it when the buffer has vowel marks. With such rows
// all text is drawn on one baseline (draw_string()). Without an Arabic letter
// nothing changes.
//
// mArabic says what the buffer holds. It is kept up to date from the text that is
// inserted and deleted. Only deleting an Arabic letter looks through the buffer,
// up to the next one.
//

#include <config.h>

enum {
  ARABIC_LETTERS = 1,  // a character of the Arabic script
  ARABIC_MARKS = 2     // a vowel mark, above or below a letter
};

#if USE_PANGO

/* Which of the two the character at s is, whose first byte is 0xD8 or more. */
static int arabic_kind(const unsigned char *s) {
  unsigned c;
  if (s[0] <= 0xDD) c = ((s[0] & 0x1F) << 6) | (s[1] & 0x3F);
  else if (s[0] == 0xE0 || s[0] == 0xEF) c = ((s[0] & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
  else return 0;
  if ((c >= 0x0610 && c <= 0x061A) || (c >= 0x064B && c <= 0x065F) || c == 0x0670 ||
      (c >= 0x06D6 && c <= 0x06ED) || (c >= 0x08CA && c <= 0x08FF))
    return ARABIC_LETTERS | ARABIC_MARKS;
  if ((c >= 0x0600 && c <= 0x06FF) || (c >= 0x0750 && c <= 0x077F) || (c >= 0x0870 && c <= 0x08FF) ||
      (c >= 0xFB50 && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFC))
    return ARABIC_LETTERS;
  return 0;
}

/* The kinds among the n bytes at s. Stops when it has found all of wanted. */
static int arabic_kinds(const char *s, int n, int wanted) {
  int found = 0;
  for (const char *end = s + n; s < end; s++) {
    if ((unsigned char)*s < 0xD8) continue;
    unsigned char c[3] = { (unsigned char)s[0], 0, 0 };
    if (s + 1 < end) c[1] = s[1];
    if (s + 2 < end) c[2] = s[2];
    found |= arabic_kind(c);
    if ((found & wanted) == wanted) break;
  }
  return found;
}

/* The same for the bytes start..end of a buffer, whose gap can cut them in two
 (never inside a character). */
static int arabic_kinds(const Fl_Text_Buffer *buffer, int start, int end, int wanted) {
  int found = 0;
  while (start < end && (found & wanted) != wanted) {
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
    found |= arabic_kinds(buffer->address(start), n, wanted & ~found);
    start += n;
  }
  return found;
}

#endif // USE_PANGO

/* Which Arabic letters the rows have to hold. */
int Fl_Text_Display::arabic_letters() const {
  return mArabic | (mSameRows ? mSameRows->mArabic : 0);
}

/* Keeps mArabic up to date: nInserted bytes are new at pos, and deletedText is
 gone from there. */
void Fl_Text_Display::arabic_modified(int pos, int nInserted, const char *deletedText) {
#if USE_PANGO
  int before = mArabic;
  const int both = ARABIC_LETTERS | ARABIC_MARKS;
  if (mArabic && deletedText) {
    int gone = mArabic & arabic_kinds(deletedText, (int)strlen(deletedText), mArabic);
    if (gone)
      mArabic = (mArabic & ~gone) | arabic_kinds(mBuffer, 0, mBuffer->length(), gone);
  }
  if (mArabic != both && nInserted > 0)
    mArabic |= arabic_kinds(mBuffer, pos, pos + nInserted, both & ~mArabic);
  if (mArabic != before && mSameRows) mSameRows->display_needs_recalc();
#else
  (void)pos; (void)nInserted; (void)deletedText;
#endif
}

/* Adds the room to mMaxsize, for the display's fonts and their sizes. */
void Fl_Text_Display::arabic_rows() {
  mRoomAbove = mRoomBelow = 0;
  int letters = arabic_letters();
  if (!letters) return;
  Fl_Font font = fl_font();
  Fl_Fontsize size = fl_size();
  for (int i = -1; i < mNStyles; i++) {
    if (i < 0) fl_font(textfont(), textsize());
    else fl_font(mStyleTable[i].font, mStyleTable[i].size);
    for (int marks = 0; marks <= (letters & ARABIC_MARKS ? 1 : 0); marks++) {
      int above, below;
      fl_graphics_driver->arabic_ink(marks != 0, above, below);
      mRoomAbove = max(mRoomAbove, above - (mMaxsize - fl_descent()));
      mRoomBelow = max(mRoomBelow, below - fl_descent());
    }
  }
  fl_font(font, size);
  mMaxsize += mRoomAbove + mRoomBelow;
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
