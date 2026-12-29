//
// A small map from numbers to numbers, for FerrisPad's fork of fltk-sys.
//
// *** THIS FILE IS NOT PART OF FLTK 1.4.5. ***
// Added by FerrisPad (https://github.com/fedro86/ferrispad) on 2026-12-28. It is
// under the same license as FLTK, see the file "COPYING". Source of the changed
// library: https://github.com/fedro86/fltk-sys-ferrispad
//
// fltk-sys does not link the C++ runtime, which the standard containers need.
//

#ifndef FL_SMALL_MAP_H
#define FL_SMALL_MAP_H

class Fl_Small_Map {
public:
  struct Entry { unsigned long long key; int value; };
private:
  Entry *mEntries;
  int mSize, mUsed; // mSize is a power of 2
  Fl_Small_Map(const Fl_Small_Map &);
  Fl_Small_Map &operator=(const Fl_Small_Map &);
  Entry *place(unsigned long long key) const {
    unsigned long long hash = key * 0x9E3779B97F4A7C15ULL;
    int i = (int)(hash >> 40) & (mSize - 1);
    while (mEntries[i].key && mEntries[i].key != key) i = (i + 1) & (mSize - 1);
    return mEntries + i;
  }
public:
  Fl_Small_Map() : mEntries(new Entry[64]()), mSize(64), mUsed(0) {}
  ~Fl_Small_Map() { delete[] mEntries; }
  int used() const { return mUsed; }
  /* The entries are 0..size() - 1, the ones with key 0 are free. */
  int size() const { return mSize; }
  const Entry &entry(int i) const { return mEntries[i]; }
  /* The value for a key other than 0, or NULL. */
  int *find(unsigned long long key) const {
    Entry *e = place(key);
    return e->key ? &e->value : 0;
  }
  /* A key that is not there yet. It stays for as long as the map. */
  void add(unsigned long long key, int value) {
    if (2 * mUsed >= mSize) {
      Entry *old = mEntries;
      int n = mSize;
      mSize *= 2;
      mEntries = new Entry[mSize]();
      for (int i = 0; i < n; i++)
        if (old[i].key) *place(old[i].key) = old[i];
      delete[] old;
    }
    Entry *e = place(key);
    e->key = key;
    e->value = value;
    mUsed++;
  }
};

#endif // FL_SMALL_MAP_H
