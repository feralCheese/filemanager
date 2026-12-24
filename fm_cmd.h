// fm_cmd - the command table: one entry per user command. Menus, keyboard
// shortcuts (and later the context menu) are all generated from it, so a
// command's label, shortcut and enable rule live in exactly one place.
#pragma once

#include <exec/types.h>

enum fm_cmd {
	FM_CMD_NONE = 0,
	// File
	FM_CMD_OPEN,
	FM_CMD_CUT,       // clipboard
	FM_CMD_CLIPCOPY,
	FM_CMD_PASTE,
	FM_CMD_COPY,      // Copy To... (destination chooser)
	FM_CMD_MOVE,
	FM_CMD_RENAME,
	FM_CMD_DELETE,
	FM_CMD_NEWDIR,
	FM_CMD_ATTRS,
	FM_CMD_PACK,      // create an archive from the selection: one command
	FM_CMD_PACK2,     // per provider that creates archives (registration
	FM_CMD_PACK3,     // order; unused ones are hidden), FM_PACK_SLOTS
	FM_CMD_TEST,      // integrity test of the selected archive
	FM_CMD_SELALL,
	FM_CMD_SELNONE,
	FM_CMD_FIND,
	FM_CMD_CLI_HERE,  // open a CLI in a drawer
	FM_CMD_PROPS,     // properties card of an item / the shown location
	FM_CMD_OPTIONS,   // File > Options submenu (its items are FM_IS_SUB)
	FM_CMD_TOOLBAR,   // show/hide the address toolbar (change address-toolbar)
	FM_CMD_QUIT,
	// View
	FM_CMD_VIEW_ICONS,
	FM_CMD_VIEW_LIST,
	FM_CMD_VIEW_DETAILS,
	FM_CMD_VIEW_LARGE, // Large Icons (enhanced systems; large-icons-view)
	FM_CMD_SORT_NAME,  // sort key (one of four)
	FM_CMD_SORT_SIZE,
	FM_CMD_SORT_DATE,
	FM_CMD_SORT_TYPE,
	FM_CMD_SORT_NONE,  // disk order (the default; FM_IS_SORT group too)
	FM_CMD_SORT_REV,   // toggles
	FM_CMD_DIRS_FIRST,
	FM_CMD_REFRESH,
	FM_CMD_BACK,      // navigation history (change address-toolbar)
	FM_CMD_FORWARD,
	FM_CMD_UP,        // the parent drawer
	// Help
	FM_CMD_KEYS,
	FM_CMD_ABOUT,
	FM_CMD_COUNT
};

#define FM_PACK_SLOTS 3 // FM_CMD_PACK .. FM_CMD_PACK3

// Enable rules, evaluated against struct fm_ui_state.
#define FM_NEED_SEL   0x01 // at least one entry selected
#define FM_NEED_ONE   0x02 // exactly one entry selected
#define FM_NEED_DIR   0x04 // a current directory is shown
#define FM_IS_VIEW    0x08 // view mode item: checkmark, mutually exclusive
#define FM_IS_SORT    0x10 // sort key item: checkmark, mutually exclusive
#define FM_IS_TOGGLE  0x20 // independent on/off checkmark
#define FM_IS_CHECK   (FM_IS_VIEW | FM_IS_SORT | FM_IS_TOGGLE)
#define FM_IS_SEP     0x40 // separator line between groups (cmd NONE)
#define FM_NEED_ANY   0x80 // something to act on: a selection or a location
#define FM_IS_SUB     0x100 // item of the submenu of the item before it

enum fm_menu_id { FM_MENU_FILE, FM_MENU_EDIT, FM_MENU_VIEW, FM_MENU_HELP,
		  FM_MENU_COUNT };

struct fm_cmd_def {
	UBYTE cmd;      // enum fm_cmd
	UBYTE menu;     // enum fm_menu_id
	char key;       // Right-Amiga shortcut letter, 0 = none
	UWORD needs;    // FM_NEED_* / FM_IS_VIEW / FM_IS_SUB
	const char *label;
};

// What the enable rules look at. The pane/tree (tasks 3.2-3.4) keep this
// current; until then the selection count is driven by Select All/Clear.
struct fm_ui_state {
	UWORD selected; // number of selected entries
	UBYTE has_dir;  // a directory is displayed
	UBYTE view;     // FM_CMD_VIEW_ICONS / _LIST / _DETAILS
	UBYTE sort;     // FM_CMD_SORT_NONE / _NAME / _SIZE / _DATE / _TYPE
	UBYTE sort_rev; // descending
	UBYTE dirs_first; // drawers grouped before files
};
