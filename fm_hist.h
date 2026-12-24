// fm_hist - where the user has been this session, for Back and Forward
// (change address-toolbar).
//
// Locations in the order they were shown ("" = the computer root), with a
// current position. Paths are packed into one buffer from the scratch
// pool; when it is full the oldest locations are forgotten.
#ifndef FM_HIST_H
#define FM_HIST_H

int fm_hist_init(void); // 0: no memory - Back/Forward stay unavailable

// A location was shown. Ignored when it is the current entry, or when it
// came from Back/Forward (fm_hist_move). Locations ahead of the current
// one are dropped first, as in Explorer.
void fm_hist_push(const char *path);

// The location dir steps away (-1 back, +1 forward), or 0 if none.
const char *fm_hist_peek(int dir);
// Step there (after the location has been shown).
void fm_hist_move(int dir);
// Forget the location dir steps away (it no longer exists).
void fm_hist_drop(int dir);

int fm_hist_can(int dir); // 1 if fm_hist_peek(dir) would find one

#endif
