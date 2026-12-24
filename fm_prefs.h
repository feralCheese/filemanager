// fm_prefs - settings kept between runs: the name shown for the computer
// root (default "Amiga"), the tree/pane divider position, and the view of
// the folders the user changed it in (the FM_PREFS_FOLDERS most recent).
//
// Stored as text lines "KEY=value" in FileManager.prefs ("COMPUTER=name",
// "SPLIT=333", "FOLDER=view,sort,reverse,drawersfirst,path"):
//   Kickstart 2.0+: ENVARC:FileManager.prefs (kept), copied to ENV: (live)
//   Kickstart 1.3:  S:FileManager.prefs (1.3 has no ENV:/ENVARC:), and
//                   on 2.0+ when there is no ENVARC: (booted from a floppy
//                   without a Workbench startup)
// No requesters: a missing or write-protected disk is an error code.
#pragma once

#include <exec/types.h>

// Read the settings (missing file: defaults). Needs dos.library open.
void fm_prefs_load(void);

// The computer root's name.
const char *fm_prefs_computer_name(void);

// Set and save it. The new name is used for this run even when saving
// fails. Returns 0 or an FM_ERR_* code (fm_provider.h).
int fm_prefs_set_computer_name(const char *name);

// Divider position: the tree's share of the width in 1/1000 (100-900),
// 0 = not set. Saved by fm_prefs_flush().
UWORD fm_prefs_split(void);
void fm_prefs_set_split(UWORD permille);

// The address toolbar shown (1, the default) or switched off (change
// address-toolbar). Saved by fm_prefs_flush().
int fm_prefs_toolbar(void);
void fm_prefs_set_toolbar(int on);

// Per-folder view: view 0 icons / 1 list / 2 details, sort 0 none / 1 name
// / 2 size / 3 date / 4 type, rev and dirs 0/1. get returns 1 when the
// folder has a saved view. set remembers it (most recent first); saved by
// fm_prefs_flush().
#define FM_PREFS_FOLDERS 20
int fm_prefs_folder_get(const char *path, UBYTE *view, UBYTE *sort,
			UBYTE *rev, UBYTE *dirs);
void fm_prefs_folder_set(const char *path, UBYTE view, UBYTE sort, UBYTE rev,
			 UBYTE dirs);

// Save if anything changed (at exit).
void fm_prefs_flush(void);
