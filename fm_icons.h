// fm_icons - real Workbench icons for the Large Icons view (change
// large-icons-view).
//
// A small cache of the shown drawer's icons, keyed by entry name, filled
// lazily (the pane asks for the visible entries while the program is
// idle). icon.library 44+ (OS 3.5) loads with GetIconTagList - remapped
// for the screen, default icons for entries without a .info - and draws
// with DrawIconStateA; earlier versions use GetDiskObject and the icon's
// own images. Icons larger than the cell's image area are scaled down
// (BitMapScale through off-screen bitmaps). Only used on enhanced systems:
// the cache is allocated on first use.
#ifndef FM_ICONS_H
#define FM_ICONS_H

#include <exec/types.h>
#include <graphics/rastport.h>
#include <intuition/screens.h>

#define FM_ICON_AREA_W 64 // image area of a Large Icons cell (pixels)
#define FM_ICON_AREA_H 48

enum { FM_ICON_UNKNOWN, FM_ICON_LOADED, FM_ICON_NONE };

// What the cache knows about entry name of the shown drawer.
int fm_icons_state(const char *name);

// Load the icon of entry name in drawer dir ("" = the computer root,
// where name is a volume "Work:"). has_info: a "<name>.info" is known to
// exist (1), known not to (0), or unknown (-1); without one, icon.library
// 44+ gives the default icon for the type, earlier versions none. Marks
// the entry FM_ICON_NONE when there is nothing to show (or chip memory is
// low). Quiet: no requesters.
void fm_icons_load(struct Screen *scr, const char *dir, const char *name,
		   int has_info, int is_dir);

// Draw entry name's icon centred in the area (x, y, FM_ICON_AREA_W x
// FM_ICON_AREA_H) of rp: its selected look if selected. Returns 0 when
// it has no loaded icon (the caller draws its placeholder).
int fm_icons_draw(struct RastPort *rp, const char *name, WORD x, WORD y,
		  int selected);

void fm_icons_flush(void); // forget every icon (drawer or view change)
void fm_icons_free(void);  // at exit

#endif
