// fm_size - sizes for people: bytes below 1K, then K, M and G (powers of
// 1024), with one decimal below 10 of the unit (like ls -h): "512",
// "4.5K", "812K", "1.2M", "35M", "2.1G". Shared by the pane, status
// line, progress window and the properties cards so every size reads the
// same way.
#pragma once

#include <exec/types.h>

// Append the size of v bytes at b[n] (b holds max bytes with its NUL);
// returns the new length. Below 1024 bytes: the plain number, with
// " bytes" after it when bytes_word is set.
int fm_size_bytes(char *b, int n, int max, ULONG v, int bytes_word);

// The same for a size given in KB (volume capacities, memory): "879K",
// "1.4M", "128M", "3.9G". 0 gives "0K".
int fm_size_kb(char *b, int n, int max, ULONG kb);

// The same, appended to the fm_str text builder's current text; return
// its length.
int fm_bsize(ULONG v, int bytes_word);
int fm_bkb(ULONG kb);
