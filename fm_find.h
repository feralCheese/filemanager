// fm_find - streaming find-files (task 5.2, design D8).
//
// Walks a directory (and optionally its subdirectories) through the
// provider interface and hands each match to the pane as it is found. The
// walk is incremental: the event loop calls fm_find_step() between input
// events, so the window stays usable and the search can be stopped at any
// moment without leaving anything open (fm_find_stop closes every handle).
#pragma once

#include <exec/types.h>

// Start searching root for names matching pattern ('*' any run, '?' one
// character, AmigaDOS "#?" accepted as '*'; case-insensitive). Returns 0
// or FM_ERR_* (root cannot be read).
int fm_find_start(const char *root, const char *pattern, int recurse);

// Examine a few more entries. Returns 1 while the search goes on.
int fm_find_step(void);

void fm_find_stop(void);
int fm_find_active(void);
ULONG fm_find_found(void);     // matches so far
const char *fm_find_pattern(void);

// 1 if name matches the wildcard pattern (exposed for tests).
int fm_find_match(const char *pattern, const char *name);
