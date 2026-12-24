// fm_wb - drag and drop between Workbench and the File Manager window.
//
// Workbench -> File Manager (Kickstart 2.0+): the window is an AppWindow;
// icons dropped on it arrive as full paths and the drop point.
// File Manager -> Workbench (Workbench 3.5+, e.g. OS 3.2): a drag released
// over a Workbench drawer window is copied/moved into that drawer; the
// drawer is found by matching the window title against Workbench's list
// of open drawers. Afterwards Workbench is told about added/removed
// objects (UpdateWorkbench) so its windows show the change.
// On Kickstart 1.3 every call does nothing.
#pragma once

#include <exec/types.h>
#include <intuition/intuition.h>

// Make win an AppWindow (1) or not (0: no Workbench / 1.3).
int fm_wb_open(struct Window *win);
void fm_wb_close(void);
ULONG fm_wb_sigmask(void);

// Icons dropped on the window: 1 with the drop point (window
// coordinates), the item count, their full paths (NUL-separated, valid
// until the next call or fm_wb_close) and the keyboard qualifiers at that
// moment (Shift/Ctrl decide move/copy); 0 if none is waiting.
int fm_wb_next_drop(WORD *x, WORD *y, UWORD *count, const char **paths,
		    UWORD *qual);

// The Workbench window at screen point (sx, sy): 1 and its drawer path
// in out (FM_MAX_PATH bytes) when it is a drawer window we can place;
// -1 with *why set when it is a Workbench window we cannot use (the
// desktop, two open drawers of that name, Workbench before 3.5); 0 when
// it is no Workbench window.
int fm_wb_drawer_at(WORD sx, WORD sy, char *out, const char **why);

// The window at screen point (sx, sy), 0 for none: a cheap test (no
// Workbench call) for whether fm_wb_drawer_at needs asking again while a
// drag moves (change drag-feedback). Only compared, never used.
APTR fm_wb_window_at(WORD sx, WORD sy);

// Tell Workbench that path was added (1) or removed (0).
void fm_wb_notify(const char *path, int added);

// 1 if a and b are on the same volume (assigns resolved on 2.0+).
int fm_wb_same_volume(const char *a, const char *b);

// Open a file exactly as a Workbench double-click would (its icon's tool
// types / default tool, DefIcons for files without one): 1 if Workbench
// (3.5+) took it, 0 if it cannot (then the caller decides).
int fm_wb_open_object(const char *path);
