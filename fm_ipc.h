// fm_ipc - several File Manager windows working together: each running
// instance owns a public message port "FileManager.<n>" (n = 1..9) that
// records its window. Dropping a drag on another instance's window sends
// it the dragged items' paths; it copies them into the drawer under the
// drop point. Works on every Kickstart (no Workbench AppWindows needed).
#pragma once

#include <exec/types.h>
#include <intuition/intuition.h>

#define FM_IPC_MAX 9

// Register this instance's port for window win. Returns its number
// (1..FM_IPC_MAX), 0 if none is free or memory is short (then the
// instance works alone).
int fm_ipc_open(struct Window *win);
void fm_ipc_close(void);

// Signal mask to Wait() on (0 when not open).
ULONG fm_ipc_sigmask(void);

// The number of the other File Manager whose window is front-most at
// screen point (sx, sy), or 0 (ours, another program's, or none).
int fm_ipc_window_at(WORD sx, WORD sy);

// Send paths (count NUL-separated strings, size bytes in all) to the
// File Manager window under screen point (sx, sy), if there is one other
// than ours. Returns that instance's number, 0 when no other File Manager
// window is there, -1 when sending failed (memory).
int fm_ipc_send_drop(WORD sx, WORD sy, const char *paths, ULONG size,
		     UWORD count, UWORD qual);

// Ask instance `to` to re-read its listing (its items were moved away).
int fm_ipc_send_refresh(int to);

// The next message from another instance: 1 = a drop, with the drop
// point (window coordinates), item count, the paths (NUL-separated, valid
// until the next call or fm_ipc_close), the qualifiers at the drop and
// the sender's number; 2 = a refresh request; 0 = none waiting. The
// sender does not wait for the copy.
int fm_ipc_next_drop(WORD *x, WORD *y, UWORD *count, const char **paths,
		     UWORD *qual, int *from);
