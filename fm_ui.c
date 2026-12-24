// fm_ui - main window, WB1.3-era menus and input dispatch (task 3.1).
//
// Menus use the classic Menu/MenuItem/IntuiText structures (no GadTools on
// KS1.3), built at startup from the command table into static storage.
// Right-Amiga shortcuts are Intuition COMMSEQ items, so they arrive as
// MENUPICK like a mouse selection and obey the same enabled state. Del and
// Help are handled as RAWKEY and checked against the same rules.
#include "support/gcc8_c_support.h"
#include "fm_sys.h"
#include "fm_ui.h"
#include "fm_tree.h"
#include "fm_pane.h"
#include "fm_progress.h"
#include "fm_ops.h"
#include "fm_dialog.h"
#include "fm_clip.h"
#include "fm_find.h"
#include "fm_shell.h"
#include "fm_assoc.h"
#include "fm_prefs.h"
#include "fm_hw.h"
#include "fm_size.h"
#include "fm_str.h"
#include "fm_version.h"
#include "fm_ipc.h"
#include "fm_wb.h"
#include "fm_volwatch.h"
#include "fm_dragimg.h"
#include "fm_notify.h"
#include "fm_hist.h"
#include "fm_icons.h"

#include <exec/types.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <devices/inputevent.h>
#include <graphics/gfxbase.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <intuition/intuitionbase.h>
#include <libraries/gadtools.h>
#include <proto/gadtools.h>
#include <inline/exec.h>

extern struct ExecBase *SysBase;
struct GfxBase *GfxBase; // RectFill (graphics.library, any version)

// Raw key codes (Amiga keyboard).
#define RAWKEY_DEL  0x46
#define RAWKEY_HELP 0x5F
#define RAWKEY_TAB  0x42
#define RAWKEY_RETURN 0x44
#define RAWKEY_SPACE 0x40
#define RAWKEY_ESC  0x45
#define RAWKEY_UPK  0x4C
#define RAWKEY_DOWNK 0x4D
#define RAWKEY_UP   0x80 // key-up flag

// Text metrics of the default font, which KS1.3 also uses for the
// Workbench screen and its menus: topaz 8 (80 columns) or topaz 9 (60
// columns, the default without saved Preferences). Read at startup.
static WORD font_w = 8;
static WORD item_h = 10; // font height + 2
static WORD tree_row_h = 10; // tree rows: item_h, more on tall screens
#define FONT_W font_w
#define ITEM_H item_h

// Menus in Windows Explorer's layout: File (the item itself), Edit (the
// clipboard and the selection), View, Help, with separator lines between
// groups of related commands. Separators are entries with FM_IS_SEP.
#define SEP(m) { FM_CMD_NONE, m, 0, FM_IS_SEP, "" }
// "Create ZIP...", "Create LHA...": filled from the registered archive
// providers at startup (pack_setup); a slot without one is hidden.
static char pack_label[FM_PACK_SLOTS][24];
static struct fm_cmd_def cmds[] = {
	{ FM_CMD_OPEN,         FM_MENU_FILE, 'O', FM_NEED_ONE, "Open" },
	SEP(FM_MENU_FILE),
	{ FM_CMD_NEWDIR,       FM_MENU_FILE, 'N', FM_NEED_DIR, "New Drawer..." },
	SEP(FM_MENU_FILE),
	{ FM_CMD_RENAME,       FM_MENU_FILE, 'R', FM_NEED_ONE, "Rename..." },
	{ FM_CMD_DELETE,       FM_MENU_FILE, 'D', FM_NEED_SEL, "Delete" },
	SEP(FM_MENU_FILE),
	{ FM_CMD_PACK,         FM_MENU_FILE, 'P', FM_NEED_SEL, pack_label[0] },
	{ FM_CMD_PACK2,        FM_MENU_FILE, 0,   FM_NEED_SEL, pack_label[1] },
	{ FM_CMD_PACK3,        FM_MENU_FILE, 0,   FM_NEED_SEL, pack_label[2] },
	{ FM_CMD_TEST,         FM_MENU_FILE, 'Y', FM_NEED_ONE, "Test Archive" },
	SEP(FM_MENU_FILE),
	{ FM_CMD_CLI_HERE,     FM_MENU_FILE, 'E', FM_NEED_DIR, "CLI Here" },
	SEP(FM_MENU_FILE),
	{ FM_CMD_ATTRS,        FM_MENU_FILE, 'I', FM_NEED_SEL, "Attributes..." },
	{ FM_CMD_PROPS,        FM_MENU_FILE, 'S', 0,           "Properties..." },
	SEP(FM_MENU_FILE),
	{ FM_CMD_OPTIONS,      FM_MENU_FILE, 0,   0,           "Options" },
	{ FM_CMD_TOOLBAR,      FM_MENU_FILE, 0,   FM_IS_TOGGLE | FM_IS_SUB,
							"Address Toolbar" },
	SEP(FM_MENU_FILE),
	{ FM_CMD_QUIT,         FM_MENU_FILE, 'Q', 0,           "Quit" },
	{ FM_CMD_CUT,          FM_MENU_EDIT, 'X', FM_NEED_SEL, "Cut" },
	{ FM_CMD_CLIPCOPY,     FM_MENU_EDIT, 'C', FM_NEED_SEL, "Copy" },
	{ FM_CMD_PASTE,        FM_MENU_EDIT, 'V', FM_NEED_DIR, "Paste" },
	SEP(FM_MENU_EDIT),
	{ FM_CMD_COPY,         FM_MENU_EDIT, 'T', FM_NEED_SEL, "Copy To..." },
	{ FM_CMD_MOVE,         FM_MENU_EDIT, 'M', FM_NEED_SEL, "Move To..." },
	SEP(FM_MENU_EDIT),
	{ FM_CMD_SELALL,       FM_MENU_EDIT, 'A', FM_NEED_DIR, "Select All" },
	{ FM_CMD_SELNONE,      FM_MENU_EDIT, 'Z', FM_NEED_SEL, "Clear Selection" },
	SEP(FM_MENU_EDIT),
	{ FM_CMD_FIND,         FM_MENU_EDIT, 'F', FM_NEED_DIR, "Find..." },
	{ FM_CMD_VIEW_ICONS,   FM_MENU_VIEW, '1', FM_IS_VIEW,  "Icons" },
	{ FM_CMD_VIEW_LIST,    FM_MENU_VIEW, '2', FM_IS_VIEW,  "List" },
	{ FM_CMD_VIEW_DETAILS, FM_MENU_VIEW, '3', FM_IS_VIEW,  "Details" },
	{ FM_CMD_VIEW_LARGE,   FM_MENU_VIEW, '4', FM_IS_VIEW,  "Large Icons" },
	SEP(FM_MENU_VIEW),
	{ FM_CMD_SORT_NONE,    FM_MENU_VIEW, 0,   FM_IS_SORT,  "Unsorted" },
	{ FM_CMD_SORT_NAME,    FM_MENU_VIEW, 0,   FM_IS_SORT,  "Sort by Name" },
	{ FM_CMD_SORT_SIZE,    FM_MENU_VIEW, 0,   FM_IS_SORT,  "Sort by Size" },
	{ FM_CMD_SORT_DATE,    FM_MENU_VIEW, 0,   FM_IS_SORT,  "Sort by Date" },
	{ FM_CMD_SORT_TYPE,    FM_MENU_VIEW, 0,   FM_IS_SORT,  "Sort by Type" },
	SEP(FM_MENU_VIEW),
	{ FM_CMD_SORT_REV,     FM_MENU_VIEW, 0,   FM_IS_TOGGLE, "Reverse Order" },
	{ FM_CMD_DIRS_FIRST,   FM_MENU_VIEW, 0,   FM_IS_TOGGLE, "Drawers First" },
	SEP(FM_MENU_VIEW),
	{ FM_CMD_REFRESH,      FM_MENU_VIEW, 'U', FM_NEED_DIR, "Update" },
	{ FM_CMD_BACK,         FM_MENU_VIEW, 'B', 0,           "Back" },
	{ FM_CMD_FORWARD,      FM_MENU_VIEW, 'W', 0,           "Forward" },
	{ FM_CMD_UP,           FM_MENU_VIEW, 0,   FM_NEED_DIR, "Up a Level" },
	{ FM_CMD_KEYS,         FM_MENU_HELP, 'K', 0,           "Keys..." },
	{ FM_CMD_ABOUT,        FM_MENU_HELP, 0,   0,           "About..." },
};
#define NCMDS ((int)(sizeof(cmds) / sizeof(cmds[0])))

static const char *const menu_names[FM_MENU_COUNT] = { "File", "Edit", "View",
							 "Help" };

static struct Menu menus[FM_MENU_COUNT];  // classic (KS1.3) strip
static struct MenuItem items[NCMDS];
// The strip in use and each command's item in it: the classic structs
// above, or the ones GadTools built (KS2.0+, see gt_menus()).
static struct Menu *strip;
static struct MenuItem *itemp[NCMDS];
struct Library *GadToolsBase;
static APTR visual_info;
static struct IntuiText item_text[NCMDS];
static struct Image sep_image[NCMDS]; // separator lines (classic strip)
#define SEP_H 5                       // separator item height in pixels
static UBYTE item_menu_index[NCMDS]; // item number within its menu
static UBYTE item_sub_index[NCMDS];  // subitem number, or NOSUB
// The submenu marker after an item that has one (classic strip; one such
// item in the strip: File > Options).
static struct IntuiText sub_arrow;
static int toolbar_on; // the address toolbar is shown (change address-toolbar)

static struct Window *win;
static struct fm_ui_state state;
static UBYTE enabled_now[NCMDS]; // what the strip currently shows

// Commands in no menu (menu == FM_MENU_COUNT) are hidden: the unused
// create-archive slots.
#define HIDDEN(i) (cmds[i].menu >= FM_MENU_COUNT)

// One create command per provider that creates archives, labelled with the
// provider's name: "Create ZIP...". No format is named here.
static void pack_setup(void) {
	int k, i;

	for (k = 0; k < FM_PACK_SLOTS; k++) {
		const struct fm_provider_ops *p = fm_provider_archiver(k);
		for (i = 0; i < NCMDS && cmds[i].cmd != FM_CMD_PACK + k; i++)
			;
		if (i == NCMDS)
			continue;
		if (!p) {
			cmds[i].menu = FM_MENU_COUNT;
			continue;
		}
		fm_bat(pack_label[k], sizeof(pack_label[k]));
		fm_bs("Create ");
		{
			char up[12];
			int j;
			for (j = 0; p->name[j] && j < 11; j++)
				up[j] = (char)(p->name[j] >= 'a' && p->name[j] <= 'z'
					       ? p->name[j] - 32 : p->name[j]);
			up[j] = 0;
			fm_bs(up);
		}
		fm_bs("...");
	}
}

int fm_cmd_enabled(int cmd, const struct fm_ui_state *st) {
	int i;
	for (i = 0; i < NCMDS; i++) {
		if (cmds[i].cmd != cmd)
			continue;
		if (HIDDEN(i))
			return 0;
		if (cmd == FM_CMD_BACK)
			return fm_hist_can(-1);
		if (cmd == FM_CMD_FORWARD)
			return fm_hist_can(1);
		// At the computer root with nothing selected, Rename renames the
		// computer itself.
		if (cmd == FM_CMD_RENAME && st->selected == 0 && !st->has_dir)
			return 1;
		if ((cmds[i].needs & FM_NEED_SEL) && st->selected == 0)
			return 0;
		if ((cmds[i].needs & FM_NEED_ONE) && st->selected != 1)
			return 0;
		if ((cmds[i].needs & FM_NEED_DIR) && !st->has_dir)
			return 0;
		if ((cmds[i].needs & FM_NEED_ANY) && !st->selected && !st->has_dir)
			return 0;
		return 1;
	}
	return 0;
}

static const char *cmd_label(int cmd) {
	int i;
	for (i = 0; i < NCMDS; i++)
		if (cmds[i].cmd == cmd)
			return cmds[i].label;
	return "?";
}

// Forward/dependent helpers used by the drag & drop code (task 4.5).
static void run_transfer(int move, const char *dest_dir);
static void cmd_copy_to(int move);

// ---- menu strip -------------------------------------------------------------

static void build_menus(void) {
	int m, i;
	WORD menu_x = 0;

	for (m = 0; m < FM_MENU_COUNT; m++) {
		struct MenuItem *prev = 0;
		WORD width = 0, y = 0;
		int n = 0, has_check = 0;

		// Widest label (+ shortcut column) decides the item box width.
		for (i = 0; i < NCMDS; i++) {
			WORD w;
			if (cmds[i].menu != m || (cmds[i].needs & FM_IS_SUB))
				continue;
			w = (WORD)(strlen(cmds[i].label) * FONT_W);
			if (i + 1 < NCMDS && (cmds[i + 1].needs & FM_IS_SUB))
				w += 3 * FONT_W; // room for the submenu marker
			if (cmds[i].key) // gap + Amiga glyph + key letter
				w += 2 * FONT_W + COMMWIDTH + FONT_W;
			if (cmds[i].needs & FM_IS_CHECK)
				has_check = 1;
			if (w > width)
				width = w;
		}
		width += (has_check ? CHECKWIDTH : 4) + 4; // text inset + right margin

		for (i = 0; i < NCMDS; i++) {
			struct MenuItem *it = &items[i];
			struct IntuiText *t = &item_text[i];
			if (cmds[i].menu != m)
				continue;
			item_sub_index[i] = NOSUB;
			if (cmds[i].needs & FM_IS_SUB) {
				// A submenu item: placed beside its parent (prev),
				// numbered within it; the parent's row is not used up.
				static WORD sub_w, sub_y;
				static int sub_n;
				struct MenuItem *last;
				if (!prev)
					continue;
				if (!prev->SubItem) { // the first: size the box
					int j;
					sub_w = 0;
					for (j = i; j < NCMDS && (cmds[j].needs & FM_IS_SUB); j++) {
						WORD w = (WORD)(strlen(cmds[j].label) * FONT_W);
						if (w > sub_w)
							sub_w = w;
					}
					sub_w = (WORD)(sub_w + CHECKWIDTH + 8);
					sub_y = 0;
					sub_n = 0;
				}
				t->FrontPen = 0;
				t->BackPen = 1;
				t->DrawMode = JAM2;
				t->LeftEdge = CHECKWIDTH;
				t->TopEdge = 1;
				t->ITextFont = 0;
				t->IText = (UBYTE *)cmds[i].label;
				t->NextText = 0;
				it->LeftEdge = (WORD)(width - 2 * FONT_W);
				it->TopEdge = sub_y;
				it->Width = sub_w;
				it->Height = ITEM_H;
				it->Flags = ITEMTEXT | ITEMENABLED | HIGHCOMP;
				if (cmds[i].needs & FM_IS_TOGGLE)
					it->Flags |= CHECKIT | MENUTOGGLE;
				it->ItemFill = (APTR)t;
				it->NextItem = 0;
				if (!prev->SubItem)
					prev->SubItem = it;
				else {
					for (last = prev->SubItem; last->NextItem;
					     last = last->NextItem)
						;
					last->NextItem = it;
				}
				item_menu_index[i] = item_menu_index[prev - items];
				item_sub_index[i] = (UBYTE)sub_n++;
				sub_y = (WORD)(sub_y + ITEM_H);
				continue;
			}
			if (cmds[i].needs & FM_IS_SEP) {
				// A 1-pixel line in the text pen across the box
				// (an Image with no data: PlanePick 0 fills it
				// with PlaneOnOff = pen 0).
				struct Image *im = &sep_image[i];
				memset(im, 0, sizeof(*im));
				im->LeftEdge = 2;
				im->TopEdge = SEP_H / 2;
				im->Width = (WORD)(width - 4);
				im->Height = 1;
				im->Depth = 1;
				it->LeftEdge = 0;
				it->TopEdge = y;
				it->Width = width;
				it->Height = SEP_H;
				it->Flags = ITEMENABLED | HIGHNONE;
				it->ItemFill = (APTR)im;
				item_menu_index[i] = (UBYTE)n++;
				if (prev)
					prev->NextItem = it;
				else
					menus[m].FirstItem = it;
				prev = it;
				y += SEP_H;
				continue;
			}
			t->FrontPen = 0; // menu text pens as on the WB1.3 screen
			t->BackPen = 1;
			t->DrawMode = JAM2;
			t->LeftEdge = (WORD)(has_check ? CHECKWIDTH : 4);
			t->TopEdge = 1;
			t->ITextFont = 0;
			t->IText = (UBYTE *)cmds[i].label;
			t->NextText = 0;

			it->LeftEdge = 0;
			it->TopEdge = y;
			it->Width = width;
			it->Height = ITEM_H;
			it->Flags = ITEMTEXT | ITEMENABLED | HIGHCOMP;
			if (cmds[i].key) {
				it->Flags |= COMMSEQ;
				it->Command = (BYTE)cmds[i].key;
			}
			if (cmds[i].needs & FM_IS_TOGGLE)
				it->Flags |= CHECKIT | MENUTOGGLE;
			else if (cmds[i].needs & (FM_IS_VIEW | FM_IS_SORT)) {
				UBYTE group = cmds[i].needs & (FM_IS_VIEW | FM_IS_SORT);
				int j, k = 0;
				it->Flags |= CHECKIT;
				// Exclude the other items of the same group (bit = item
				// number within the menu).
				for (j = 0; j < NCMDS; j++) {
					if (cmds[j].menu != m)
						continue;
					if (j != i && (cmds[j].needs & group))
						it->MutualExclude |= 1L << k;
					k++;
				}
			}
			it->ItemFill = (APTR)t;
			if (i + 1 < NCMDS && (cmds[i + 1].needs & FM_IS_SUB)) {
				// "Options  »": the marker at the right of the box
				sub_arrow.FrontPen = 0;
				sub_arrow.BackPen = 1;
				sub_arrow.DrawMode = JAM2;
				sub_arrow.LeftEdge = (WORD)(width - 2 * FONT_W - 2
							     - t->LeftEdge);
				sub_arrow.TopEdge = 0;
				sub_arrow.ITextFont = 0;
				sub_arrow.IText = (UBYTE *)"\xBB";
				sub_arrow.NextText = 0;
				t->NextText = &sub_arrow;
			}
			item_menu_index[i] = (UBYTE)n++;
			if (prev)
				prev->NextItem = it;
			else
				menus[m].FirstItem = it;
			prev = it;
			y += ITEM_H;
		}

		menus[m].LeftEdge = menu_x;
		menus[m].TopEdge = 0;
		menus[m].Width = (WORD)(strlen(menu_names[m]) * FONT_W + 2 * FONT_W);
		menus[m].Height = ITEM_H;
		menus[m].Flags = MENUENABLED;
		menus[m].MenuName = (BYTE *)menu_names[m];
		menus[m].NextMenu = (m + 1 < FM_MENU_COUNT) ? &menus[m + 1] : 0;
		menu_x += menus[m].Width;
	}
	strip = menus;
	for (i = 0; i < NCMDS; i++)
		itemp[i] = &items[i];
}

// Kickstart 2.0+: the same strip from GadTools, laid out for the screen's
// font and look; on 3.0+ in the "New Look" (black on white, Amiga-key
// glyph) to match the window's WA_NewLookMenus. Returns 0 (and leaves the
// classic strip in place) if anything is missing.
static void gt_free(void) {
	if (GadToolsBase) {
		if (strip && strip != menus)
			FreeMenus(strip);
		if (visual_info)
			FreeVisualInfo(visual_info);
		CloseLibrary(GadToolsBase);
	}
	GadToolsBase = 0;
	visual_info = 0;
	strip = menus;
}

static int gt_menus(struct Screen *scr) {
	static struct NewMenu nm[FM_MENU_COUNT + NCMDS + 1];
	static char keys[NCMDS][2];
	struct TagItem look[2];
	struct Menu *mm;
	struct MenuItem *it;
	int m, i, n = 0;

	if (IntuitionBase->LibNode.lib_Version < 37)
		return 0;
	GadToolsBase = OpenLibrary((CONST_STRPTR)"gadtools.library", 37);
	if (!GadToolsBase)
		return 0;
	visual_info = GetVisualInfoA(scr, 0);
	if (!visual_info) {
		gt_free();
		return 0;
	}
	memset(nm, 0, sizeof(nm));
	for (m = 0; m < FM_MENU_COUNT; m++) {
		nm[n].nm_Type = NM_TITLE;
		nm[n++].nm_Label = (STRPTR)menu_names[m];
		for (i = 0; i < NCMDS; i++) {
			struct NewMenu *e;
			if (cmds[i].menu != m)
				continue;
			e = &nm[n++];
			e->nm_Type = (cmds[i].needs & FM_IS_SUB) ? NM_SUB : NM_ITEM;
			e->nm_UserData = (APTR)(ULONG)(i + 1);
			if (cmds[i].needs & FM_IS_SEP) {
				e->nm_Label = NM_BARLABEL;
				continue;
			}
			e->nm_Label = (STRPTR)cmds[i].label;
			if (cmds[i].key) {
				keys[i][0] = cmds[i].key;
				e->nm_CommKey = (STRPTR)keys[i];
			}
			// Same check/exclude rules as the classic strip.
			e->nm_Flags = (UWORD)(items[i].Flags & (CHECKIT | MENUTOGGLE));
			e->nm_MutualExclude = items[i].MutualExclude;
			e->nm_UserData = (APTR)(ULONG)(i + 1);
		}
	}
	nm[n].nm_Type = NM_END;
	look[0].ti_Tag = GTMN_NewLookMenus;
	look[0].ti_Data = IntuitionBase->LibNode.lib_Version >= 39;
	look[1].ti_Tag = TAG_DONE;
	mm = CreateMenusA(nm, 0);
	if (!mm) {
		gt_free();
		return 0;
	}
	strip = mm;
	if (!LayoutMenusA(mm, visual_info, look)) {
		gt_free();
		build_menus(); // back to the classic strip
		return 0;
	}
	for (; mm; mm = mm->NextMenu)
		for (it = mm->FirstItem; it; it = it->NextItem) {
			struct MenuItem *s;
			int c = (int)(ULONG)GTMENUITEM_USERDATA(it) - 1;
			if (c >= 0 && c < NCMDS)
				itemp[c] = it;
			for (s = it->SubItem; s; s = s->NextItem) {
				c = (int)(ULONG)GTMENUITEM_USERDATA(s) - 1;
				if (c >= 0 && c < NCMDS)
					itemp[c] = s;
			}
		}
	return 1;
}

// Whether item i's checkmark should be shown for the current state.
static int item_checked(int i) {
	UBYTE c = cmds[i].cmd;
	if (cmds[i].needs & FM_IS_VIEW)
		return c == state.view;
	if (cmds[i].needs & FM_IS_SORT)
		return c == state.sort;
	if (c == FM_CMD_SORT_REV)
		return state.sort_rev;
	if (c == FM_CMD_DIRS_FIRST)
		return state.dirs_first;
	if (c == FM_CMD_TOOLBAR)
		return toolbar_on;
	return 0;
}

static UWORD menu_number(int i) {
	return (UWORD)FULLMENUNUM(cmds[i].menu, item_menu_index[i],
				  item_sub_index[i]);
}

// Bring the strip in line with state: enable/disable items and set the
// view checkmark. Only touches items whose state changed.
static void sync_menus(void) {
	int i, checks_changed = 0;

	for (i = 0; i < NCMDS; i++) {
		int want;
		if ((cmds[i].needs & FM_IS_SEP) || HIDDEN(i))
			continue;
		want = fm_cmd_enabled(cmds[i].cmd, &state);
		if (want != enabled_now[i]) {
			if (want)
				OnMenu(win, menu_number(i));
			else
				OffMenu(win, menu_number(i));
			enabled_now[i] = (UBYTE)want;
		}
		if (cmds[i].needs & FM_IS_CHECK) {
			UWORD on = item_checked(i) ? CHECKED : 0;
			if ((itemp[i]->Flags & CHECKED) != on)
				checks_changed = 1;
		}
	}
	if (checks_changed) {
		// KS1.3 has no ResetMenuStrip: detach, edit, reattach.
		ClearMenuStrip(win);
		for (i = 0; i < NCMDS; i++)
			if (cmds[i].needs & FM_IS_CHECK) {
				itemp[i]->Flags &= ~CHECKED;
				if (item_checked(i))
					itemp[i]->Flags |= CHECKED;
			}
		SetMenuStrip(win, strip);
	}
}

// ---- status line ------------------------------------------------------------

static const char *last_cmd = "-";
static char cur_path[FM_MAX_PATH]; // current directory ("" = computer root)

// Layout (window-relative), recomputed on open and resize.
static WORD tree_x, tree_y, tree_w, tree_h, pane_x, pane_w, div_x, status_y;
static int pane_focus; // 0 = tree has the keyboard, 1 = pane
static char op_msg[64]; // result of the last operation (status line 2)
static ULONG free_kb;  // free space of the current volume
static int have_free;  // provider reported it

// Draw s at (x, y), padded/clipped to cols characters (JAM2 overwrites
// whatever was there, so no separate clear is needed).
static void draw_text(WORD x, WORD y, int cols, const char *s, int inverse) {
	static char line[100];
	struct IntuiText t;
	int n = 0;

	if (cols > (int)sizeof(line) - 1)
		cols = sizeof(line) - 1;
	if (cols <= 0)
		return;
	while (s[n] && n < cols) {
		line[n] = s[n];
		n++;
	}
	while (n < cols)
		line[n++] = ' ';
	line[n] = 0;
	t.FrontPen = (UBYTE)(inverse ? 0 : 1);
	t.BackPen = (UBYTE)(inverse ? 1 : 0);
	t.DrawMode = JAM2;
	t.LeftEdge = 0;
	t.TopEdge = 0;
	t.ITextFont = 0;
	t.IText = (UBYTE *)line;
	t.NextText = 0;
	PrintIText(win->RPort, &t, x, y);
}

// Two-line status bar. Line 1: current path, entry count, volume free space
// (or a read error). Line 2: the selection - one entry's name, size and
// protection bits, or the count and total size - plus focus and view.
static void draw_status(void) {
	static char line[100];
	const char *epath;
	int n, max = sizeof(line), err = fm_tree_last_error(&epath);
	int cols = fm_divw(win->Width - win->BorderLeft - win->BorderRight - 8, FONT_W);
	WORD x = (WORD)(win->BorderLeft + 4);
	ULONG nsel = fm_pane_selected_count();
	struct fm_entry e;

	if (fm_pane_in_results()) { // "Find '*.info' in X: 12 found ..."
		n = (fm_bat(line, max), fm_bs("Find '"));
		n = fm_bs(fm_find_pattern());
		n = fm_bs("' in ");
		n = fm_bs(cur_path[0] ? cur_path : fm_prefs_computer_name());
		n = fm_bs(" - ");
		n = fm_bn((LONG)fm_find_found());
		n = fm_bs(fm_find_active() ? " found..." : " found");
		if (fm_find_found() > fm_pane_count()) {
			n = fm_bs(" (");
			n = fm_bn((LONG)fm_pane_count());
			n = fm_bs(" shown)");
		}
	} else {
	n = (fm_bat(line, max), fm_bs(cur_path[0] ? cur_path : fm_prefs_computer_name()));
	n = fm_bs("  ");
	n = fm_bn((LONG)fm_pane_count());
	n = fm_bs(fm_pane_loading() ? " items..." : " items");
	}
	if (fm_pane_sort_skipped()) // too large to hold, shown in disk order
		n = fm_bs(" (unsorted)");
	if (!err && fm_pane_error()) {
		err = fm_pane_error();
		epath = cur_path;
	}
	if (err) {
		n = fm_bs("  Can't read ");
		n = fm_bs(epath);
		n = fm_bs(" (");
		n = fm_bn(err);
		n = fm_bs(")");
	} else if (have_free) {
		n = fm_bs("  ");
		n = fm_bkb(free_kb);
		n = fm_bs(" free");
	}
	draw_text(x, status_y, cols, line, 0);

	if (op_msg[0]) {
		n = (fm_bat(line, max), fm_bs(op_msg));
	} else if (nsel == 1 && fm_pane_in_results()) {
		// A search result: where it is matters more than its bits.
		static char rpath[FM_MAX_PATH];
		ULONG ix = 0;
		if (fm_pane_next_selected(&ix, &e)
			&& fm_pane_item_path(ix - 1, rpath) == 0)
			n = (fm_bat(line, max), fm_bs(rpath));
		else
			n = (fm_bat(line, max), fm_bs("1 selected"));
	} else if (nsel == 1 && fm_pane_selected_entry(&e)) {
		char prot[9];
		fm_prot_string(e.prot, prot);
		n = (fm_bat(line, max), fm_bs((const char *)e.name));
		n = fm_bs("  ");
		if (e.is_dir)
			n = fm_bs("Drawer");
		else
			n = fm_bsize(e.size, 1);
		n = fm_bs("  ");
		n = fm_bs(prot);
	} else if (nsel) {
		n = (fm_bat(line, max), fm_bn((LONG)nsel));
		n = fm_bs(" selected, ");
		n = fm_bsize(fm_pane_selected_bytes(), 1);
	} else {
		n = (fm_bat(line, max), fm_bs("Nothing selected"));
	}
	n = fm_bs(pane_focus ? "  [Pane] " : "  [Tree] ");
	n = fm_bs(cmd_label(state.view));
	draw_text(x, (WORD)(status_y + ITEM_H), cols, line, 0);
}

// Selection changed in the pane: menus and status follow it.
static void selection_changed(void) {
	ULONG n = fm_pane_selected_count();
	op_msg[0] = 0;
	state.selected = (UWORD)(n > 0xFFFF ? 0xFFFF : n);
	sync_menus();
	draw_status();
}

// Inner width, and the tree's width limits: at least 10 columns for the
// tree and 24 for the pane (as far as the window allows).
static WORD inner_w(void) {
	return (WORD)(win->Width - win->BorderLeft - win->BorderRight - 4);
}
static WORD tree_w_min(void) { return (WORD)(10 * FONT_W); }
static WORD tree_w_max(void) {
	WORD m = (WORD)(inner_w() - 24 * FONT_W);
	return m < tree_w_min() ? tree_w_min() : m;
}

// The window's parts follow its size: the tree takes its share of the
// width (the divider position, 1/3 by default, kept as a proportion so a
// resize keeps it), the pane the rest; the information lines sit at the
// bottom.
static void tb_layout(WORD in_x, WORD *in_y, WORD in_w);

static void layout(void) {
	WORD in_x = win->BorderLeft + 2, in_y = win->BorderTop + 2;
	WORD in_w = inner_w();
	ULONG pm = fm_prefs_split() ? fm_prefs_split() : 333;

	tb_layout(in_x, &in_y, in_w); // the address toolbar takes its row

	status_y = (WORD)(win->Height - win->BorderBottom - 2 * ITEM_H);
	tree_x = in_x;
	tree_y = in_y;
	tree_w = (WORD)(((ULONG)in_w * pm) / 1000);
	if (tree_w > tree_w_max())
		tree_w = tree_w_max();
	if (tree_w < tree_w_min())
		tree_w = tree_w_min();
	tree_h = (WORD)(status_y - 5 - in_y); // room for the separator line
	div_x = (WORD)(tree_x + tree_w + 2);
	pane_x = (WORD)(div_x + 4);
	pane_w = (WORD)(in_x + in_w - pane_x);
	fm_tree_layout(win, tree_x, tree_y, tree_w, tree_h, FONT_W,
		       tree_row_h, ITEM_H);
	fm_pane_layout(win, pane_x, tree_y, pane_w, tree_h, FONT_W, ITEM_H);
}

static void draw_toolbar(void);

static void draw_all(void) {
	struct RastPort *rp = win->RPort;

	draw_toolbar();
	fm_tree_draw();
	SetAPen(rp, 1); // tree | pane divider
	Move(rp, div_x, tree_y);
	Draw(rp, div_x, (WORD)(status_y - 3)); // meets the line below
	// The line between the work area and the two information lines.
	Move(rp, (WORD)(win->BorderLeft + 2), (WORD)(status_y - 3));
	Draw(rp, (WORD)(win->Width - win->BorderRight - 3), (WORD)(status_y - 3));
	fm_pane_draw();
	draw_status();
}

// ---- per-folder views (remembered in FileManager.prefs) ---------------------
// A folder shows the view and sort it was last given; one never changed
// shows the defaults (Icons, unsorted, drawers first).

static void remember_view(void) {
	if (fm_pane_in_results())
		return;
	fm_prefs_folder_set(cur_path, (UBYTE)(state.view - FM_CMD_VIEW_ICONS),
			    (UBYTE)(state.sort == FM_CMD_SORT_NONE ? 0
				    : state.sort - FM_CMD_SORT_NAME + 1),
			    state.sort_rev, state.dirs_first);
}

static void recall_view(void) {
	UBYTE v = 0, so = 0, r = 0, d = 1;
	fm_prefs_folder_get(cur_path, &v, &so, &r, &d);
	if (v > 3 || (v == 3 && !fm_sys_info()->enhanced))
		v = 0; // Large Icons only where offered: Icons elsewhere
	if (so > 4)
		so = 0;
	state.view = (UBYTE)(FM_CMD_VIEW_ICONS + v);
	state.sort = (UBYTE)(so ? FM_CMD_SORT_NAME + so - 1 : FM_CMD_SORT_NONE);
	state.sort_rev = (UBYTE)(r != 0);
	state.dirs_first = (UBYTE)(d != 0);
	fm_pane_config(v == 0 ? FM_VIEW_ICONS : v == 1 ? FM_VIEW_LIST
		       : v == 2 ? FM_VIEW_DETAILS : FM_VIEW_LARGE,
		       so ? FM_SORT_NAME + so - 1 : FM_SORT_NONE,
		       state.sort_rev, state.dirs_first);
}

// ---- wait pointer --------------------------------------------------------------
// Shown while the program is busy: an operation (working), a listing
// streaming in, a search. Off again before anything waits for the user
// (dialogs and cards have their own, normal pointer).

static int working, busy_shown;

static void busy_update(void) {
	int want = working || fm_pane_loading() || fm_find_active();
	if (win && want != busy_shown) {
		busy_shown = want;
		fm_busy_pointer(win, want);
	}
}

static void busy(int on) {
	working = on;
	busy_update();
}

// The tree selection is the current directory (spec: selecting a tree node
// navigates the pane).
static int nav_from_hist; // navigate() for Back/Forward: no new entry
static void tb_update(void);

static void navigate(void) {
	const struct fm_provider_ops *p;

	busy(1); // opening the drawer can take a moment (floppies)
	fm_find_stop(); // leaving the results ends any search

	state.has_dir = (UBYTE)fm_tree_selected_path(cur_path);
	state.selected = 0; // a new directory starts with nothing selected
	if (!nav_from_hist) // Back/Forward move in the history instead
		fm_hist_push(cur_path);
	recall_view();      // its own view and sort, if it has one
	sync_menus();
	p = cur_path[0] ? fm_provider_for_path(cur_path) : 0;
	have_free = p && p->volinfo
		    && p->volinfo(cur_path, &free_kb, &(ULONG){ 0 }) == 0;
	fm_pane_open(cur_path); // streams in from the event loop
	fm_notify_watch(cur_path); // other programs' changes (2.0+)
	tb_update();
	draw_status();
	busy(0); // the listing keeps it while it streams in
}

// Wipe the area inside the borders (after a resize the old status line
// would otherwise stay where it was).
static void clear_interior(void) {
	struct RastPort *rp = win->RPort;
	WORD x0 = win->BorderLeft, y0 = win->BorderTop;
	WORD x1 = (WORD)(win->Width - win->BorderRight - 1);
	WORD y1 = (WORD)(win->Height - win->BorderBottom - 1);

	if (x1 < x0 || y1 < y0)
		return;
	SetAPen(rp, 0);
	RectFill(rp, x0, y0, x1, y1);
}

// Discard input that queued up on the main window while an operation ran
// (clicks/keys meant for the dialog must not fire afterwards); keep only
// redraw requests.
static void drain_main_input(void) {
	struct IntuiMessage *m;
	int refresh = 0;
	while ((m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
		if (m->Class == IDCMP_REFRESHWINDOW || m->Class == IDCMP_NEWSIZE)
			refresh = 1;
		ReplyMsg((struct Message *)m);
	}
	if (refresh) { // repaint what the dialog covered
		BeginRefresh(win);
		draw_all();
		EndRefresh(win, TRUE);
	}
}

// After an operation that may have changed the filesystem: repaint at once
// re-read the tree (the destination may be on screen; slow on floppies)
// and re-list the current directory. (No full repaint first: the window
// is SMART_REFRESH, so what a dialog covered comes back by itself, and an
// extra repaint made the pane flash once more.)
static void after_op(void) {
	if (fm_tree_refresh()) // current directory vanished: tree moved up
		fm_tree_selected_path(cur_path);
	fm_tree_draw();
	{
		const struct fm_provider_ops *p = fm_provider_for_path(cur_path);
		have_free = p && p->volinfo
			    && p->volinfo(cur_path, &free_kb, &(ULONG){ 0 }) == 0;
	}
	state.has_dir = (UBYTE)(cur_path[0] != 0);
	state.selected = 0;
	fm_pane_open(cur_path); // selection is gone with the old listing
	fm_notify_watch(cur_path); // the drawer may have moved up
	fm_notify_drop(); // our own changes: just re-listed
	sync_menus();
	draw_status();
}

// ---- automatic refresh (change auto-refresh) --------------------------------
// Another program changed the drawer shown (fm_notify, 2.0+): read it
// again in place - scroll position, selection and cursor kept - and the
// tree's sub-drawers of it. Waits while a drag, band or divider move is
// on, or while a listing still streams in (refresh_pending). If the
// drawer itself is gone, the tree moves up as after an operation.
static int refresh_pending;

static void auto_refresh(void) {
	const struct fm_provider_ops *p;
	struct fm_entry e;
	APTR old;
	int gone;

	refresh_pending = 0;
	if (!cur_path[0] || fm_pane_in_results())
		return;
	p = fm_provider_for_path(cur_path);
	old = fm_sys_quiet(); // a missing drawer must not ask for a disk
	gone = !p || p->stat(cur_path, &e) != 0;
	fm_sys_loud(old);
	if (gone) {
		after_op(); // the tree moves to the nearest parent
		return;
	}
	if (fm_tree_refresh_selected() == 0)
		fm_tree_draw();
	have_free = p->volinfo
		    && p->volinfo(cur_path, &free_kb, &(ULONG){ 0 }) == 0;
	if (fm_pane_relist()) {
		ULONG n = fm_pane_selected_count();
		state.selected = (UWORD)(n > 0xFFFF ? 0xFFFF : n);
		sync_menus();
	}
	draw_status();
}

// "<verb> D of N[ - <error text>][, S skipped (<reason>)]" into op_msg.
// skip_err gives the reason shown for skipped items (0 = none).
static void report2(const char *verb, ULONG done, ULONG total, int err,
		    ULONG skipped, int skip_err) {
	int n = (fm_bat(op_msg, sizeof(op_msg)), fm_bs(verb));
	n = fm_bs(" ");
	n = fm_bn((LONG)done);
	n = fm_bs(" of ");
	n = fm_bn((LONG)total);
	if (err) {
		n = fm_bs(" - ");
		n = fm_bs(fm_err_text(err));
	}
	if (skipped) {
		n = fm_bs(", ");
		n = fm_bn((LONG)skipped);
		n = fm_bs(" skipped");
		if (skip_err) {
			n = fm_bs(" (");
			n = fm_bs(fm_err_text(skip_err));
			n = fm_bs(")");
		}
	}
}

static void report(const char *verb, ULONG done, ULONG total, int err,
		   ULONG skipped) {
	report2(verb, done, total, err, skipped, 0);
}

// Copy or move the selection into dest_dir with the progress dialog. Stops
// on the first error or on Cancel; completed items stay, a partial file is
// removed by fm_ops. Moves walk the selection from the end because they
// remove entries from the listed directory (see fm_pane_prev_selected).
// The destination is flushed afterwards in every case (archives write their
// index then). created: an archive file made by this batch, removed again
// if nothing went into it.
// ---- what a command acts on ---------------------------------------------------
// Commands act on the pane's selection - or, from the tree's context menu,
// on that one node: tsrc is its path (an archive node's file, without the
// trailing '/'), tdir the drawer it stands for as a destination (Paste,
// New Drawer, CLI Here). Both are "" outside a tree-menu command.

static char tsrc[FM_MAX_PATH], tdir[FM_MAX_PATH];
// ... or on a list of full paths (slist_n NUL-separated strings): items
// dropped here from another File Manager window.
static const char *slist;
static UWORD slist_n;
static void parent_of(const char *path, char *out);

static const char *dest_dir(void) { return tdir[0] ? tdir : cur_path; }

static ULONG src_count(void) {
	return slist ? slist_n : tsrc[0] ? 1 : fm_pane_selected_count();
}

// The entry at path (name = its last path part); 0 if it is gone.
static int entry_of(const char *path, struct fm_entry *e) {
	const struct fm_provider_ops *p = fm_provider_for_path(path);
	int l = (int)strlen(path), k, i;
	memset(e, 0, sizeof(*e));
	if (!p || p->stat(path, e))
		return 0;
	for (k = l; k > 0 && path[k - 1] != '/' && path[k - 1] != ':'; k--)
		;
	for (i = 0; path[k + i] && i < FM_MAX_NAME - 1; i++)
		e->name[i] = (UBYTE)path[k + i];
	e->name[i] = 0;
	return 1;
}

static int tsrc_entry(struct fm_entry *e) { return entry_of(tsrc, e); }

static ULONG src_bytes(void) {
	struct fm_entry e;
	if (slist)
		return 0; // not known without a walk: the count shows progress
	if (!tsrc[0])
		return fm_pane_selected_bytes();
	return tsrc_entry(&e) && !e.is_dir ? e.size : 0;
}

// Next source item: entry and full path. *it starts at 0 (forward) or at
// fm_pane_count() (backward: deletes and moves, which change the list).
static int src_next(ULONG *it, struct fm_entry *e, char *path, int backward) {
	if (slist) { // in list order either way; vanished items are skipped
		while (*it < slist_n) {
			const char *q = slist;
			ULONG k;
			for (k = 0; k < *it; k++)
				q += strlen(q) + 1;
			(*it)++;
			if (strlen(q) >= FM_MAX_PATH)
				return -1;
			memcpy(path, q, strlen(q) + 1);
			if (entry_of(path, e))
				return 1;
		}
		return 0;
	}
	if (tsrc[0]) {
		if (*it == 1 || !tsrc_entry(e)) // 1 = done (also backward)
			return 0;
		*it = 1;
		memcpy(path, tsrc, FM_MAX_PATH);
		return 1;
	}
	if (backward) {
		if (!fm_pane_prev_selected(it, e))
			return 0;
		return fm_pane_item_path(*it, path) == 0 ? 1 : -1;
	}
	if (!fm_pane_next_selected(it, e))
		return 0;
	return fm_pane_item_path(*it - 1, path) == 0 ? 1 : -1;
}

// The one source entry (1 item), for dialog texts; 0 if not exactly one.
static int src_single(struct fm_entry *e) {
	if (slist)
		return slist_n == 1 && entry_of(slist, e);
	if (tsrc[0])
		return tsrc_entry(e);
	return fm_pane_selected_count() == 1 && fm_pane_selected_entry(e);
}

// The drawer the sources are in ("" if unknown, as in search results).
static void src_dir(char *out) {
	if (slist)
		parent_of(slist, out);
	else if (tsrc[0])
		parent_of(tsrc, out);
	else
		memcpy(out, cur_path, FM_MAX_PATH);
}

// Drops from/to Workbench: icons go along with their objects
// (with_icons), and Workbench hears about the change (notify_wb: 1 = the
// copies/moved items were added at the destination, 2 = the sources were
// removed - a move out of a Workbench drawer).
static int with_icons, notify_wb;
static int ends_with_ci(const char *s, const char *tail);

static void icon_along(int move, const char *src, const char *dst,
		       struct fm_progress *pr) {
	static char si[FM_MAX_PATH + 6], di[FM_MAX_PATH + 6];
	const struct fm_provider_ops *p;
	struct fm_entry e;
	int ls = (int)strlen(src), ld = (int)strlen(dst);
	if (ls + 6 > FM_MAX_PATH || ld + 6 > FM_MAX_PATH)
		return;
	memcpy(si, src, (unsigned long)ls);
	memcpy(si + ls, ".info", 6);
	memcpy(di, dst, (unsigned long)ld);
	memcpy(di + ld, ".info", 6);
	p = fm_provider_for_path(si);
	if (!p || p->stat(si, &e))
		return; // no icon
	if (move)
		fm_op_move(si, di, pr);
	else
		fm_op_copy(si, di, pr);
}

// Large Icons (change large-icons-view): the view hides "<name>.info", so
// Delete and Rename take an object's icon along. A missing icon is fine.
static int icon_path(const char *p, char *out) {
	int l = (int)strlen(p);
	if (l + 6 > FM_MAX_PATH)
		return 0;
	memcpy(out, p, (unsigned long)l);
	memcpy(out + l, ".info", 6);
	return 1;
}

static void icon_delete(const char *path, struct fm_progress *pr) {
	static char ip[FM_MAX_PATH + 6];
	const struct fm_provider_ops *p;
	struct fm_entry e;
	if (!icon_path(path, ip) || !(p = fm_provider_for_path(ip))
	    || p->stat(ip, &e))
		return;
	fm_op_delete(ip, 0, pr);
}

static int icon_rename(const char *from, const char *to) {
	static char fi[FM_MAX_PATH + 6], ti[FM_MAX_PATH + 6];
	const struct fm_provider_ops *p;
	struct fm_entry e;
	if (!icon_path(from, fi) || !icon_path(to, ti)
	    || !(p = fm_provider_for_path(fi)) || p->stat(fi, &e))
		return 0; // no icon: nothing to do
	return fm_op_rename(fi, ti);
}

// Copy or move for a drop from another window (Windows rules): Shift
// moves, Ctrl copies, otherwise the same volume moves and another volume
// copies.
static int decide_move(UWORD qual, const char *src, const char *dest) {
	if (qual & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT))
		return 1;
	if (qual & IEQUALIFIER_CONTROL)
		return 0;
	return fm_wb_same_volume(src, dest);
}

// ---- counting what a batch will do -------------------------------------------
// fm_ops counts every file and drawer it processes as one item, so the
// progress totals must count the same: the contents of selected drawers,
// not just the selection. A counting pass (fm_tally, shown in the progress
// window, cancellable) gives the totals and each source entry's share;
// after an entry is done the counters are set to exactly the expected
// running total, so a move that renamed a whole drawer at once, or icons
// that travelled along, never leave "17 of 11".

static ULONG *bcnt;            // per source entry: items, bytes
static ULONG bcnt_n, bcnt_cap; // entries counted / allocated
static ULONG snap_items, snap_bytes;

static void bcnt_free(void) {
	if (bcnt)
		fm_mem_free(bcnt, bcnt_cap * 2 * sizeof(ULONG));
	bcnt = 0;
	bcnt_n = bcnt_cap = 0;
}

static void bcnt_start(ULONG entries) {
	bcnt_free();
	if (entries) {
		bcnt = fm_mem_alloc(entries * 2 * sizeof(ULONG));
		bcnt_cap = bcnt ? entries : 0;
	}
	snap_items = snap_bytes = 0;
}

// One source entry: itself plus everything below it. 1 = cancelled.
static int count_entry(struct fm_progress *pr, const char *path,
		       const struct fm_entry *e, ULONG *items, ULONG *bytes) {
	ULONG n = 1, b = e->is_dir ? 0 : e->size;

	if (e->is_dir && fm_tally_begin(path) == 0) {
		struct fm_tally t;
		int more;

		memset(&t, 0, sizeof(t));
		do {
			more = fm_tally_step(&t);
			if (fm_progress_counting(pr, *items + 1 + t.files + t.dirs,
						 *bytes + t.bytes)) {
				fm_tally_end();
				return 1;
			}
		} while (more);
		fm_tally_end();
		n += t.files + t.dirs;
		b = t.bytes;
	}
	if (bcnt_n < bcnt_cap) {
		bcnt[2 * bcnt_n] = n;
		bcnt[2 * bcnt_n + 1] = b;
	}
	bcnt_n++;
	*items += n;
	*bytes += b;
	return fm_progress_counting(pr, *items, *bytes);
}

// Count the batch sources (forward order). 1 = cancelled.
static int count_sources(struct fm_progress *pr, ULONG *items, ULONG *bytes) {
	static char path[FM_MAX_PATH];
	struct fm_entry e;
	ULONG it = 0;
	int r;

	*items = *bytes = 0;
	bcnt_start(src_count());
	while ((r = src_next(&it, &e, path, 0)) != 0) {
		if (r < 0) {
			e.is_dir = 0;
			e.size = 0;
		}
		if (count_entry(pr, path, &e, items, bytes))
			return 1;
	}
	return 0;
}

// Source entry k (in counting order) is done: counters to its share.
static void snap(struct fm_progress *pr, ULONG k) {
	if (k >= bcnt_n || k >= bcnt_cap)
		return;
	snap_items += bcnt[2 * k];
	snap_bytes += bcnt[2 * k + 1];
	pr->items_done = snap_items;
	pr->bytes_all = snap_bytes;
	if (pr->update)
		pr->update(pr);
}

static void run_batch(int move, const char *dest_dir, const char *title,
		      const char *verb, const char *created) {
	static char src[FM_MAX_PATH], dst[FM_MAX_PATH];
	struct fm_progress pr;
	struct fm_entry e;
	int backward = move && !tsrc[0] && !slist;
	ULONG idx = backward ? fm_pane_count() : 0, done = 0, k = 0;
	ULONG total = src_count(), items, bytes;
	int err = 0, ferr, r;
	// Icons go along for Workbench drops, and when Large Icons hides them
	int icons = with_icons || state.view == FM_CMD_VIEW_LARGE;

	busy(1);
	fm_progress_begin(&pr, win, title, 0, 0);
	if (count_sources(&pr, &items, &bytes))
		err = FM_ERR_CANCEL;
	else
		fm_progress_totals(&pr, items, bytes);
	while (!err && (r = src_next(&idx, &e, src, move)) != 0) {
		ULONG fk = backward ? total - 1 - k : k; // counting order
		k++;
		// The item's own path: in search results it may live anywhere
		// below the search root.
		if (r < 0 || fm_path_join(dst, dest_dir, (const char *)e.name)) {
			err = FM_ERR_NOMEM;
			break;
		}
		if (icons && ends_with_ci(src, ".info")) {
			// the icon may have travelled already with its object
			const struct fm_provider_ops *dp = fm_provider_for_path(dst);
			struct fm_entry de;
			if (dp && !dp->stat(dst, &de)) {
				done++;
				snap(&pr, fk);
				continue;
			}
		}
		err = move ? fm_op_move(src, dst, &pr) : fm_op_copy(src, dst, &pr);
		if (err)
			break;
		if (icons) // Workbench icons travel with their objects
			icon_along(move, src, dst, &pr);
		if (notify_wb & 1)
			fm_wb_notify(dst, 1);
		if (notify_wb & 2)
			fm_wb_notify(src, 0);
		done++;
		snap(&pr, fk);
	}
	bcnt_free();
	ferr = fm_op_flush(dest_dir);
	if (!err)
		err = ferr;
	if (created && !done)
		fm_op_delete(created, 1, 0);
	fm_progress_end(&pr);
	busy(0);
	drain_main_input();
	report(verb, done, total, err, 0);
	after_op();
}

static void run_transfer(int move, const char *dest_dir) {
	run_batch(move, dest_dir, move ? "Moving" : "Copying",
		  move ? "Moved" : "Copied", 0);
}

// Delete the selection (confirmed first). An item whose d bit is clear is
// reported and only deleted if the user says so (spec: no silent failure).
static void run_delete(void) {
	static char path[FM_MAX_PATH], line[48];
	struct fm_progress pr;
	struct fm_entry e;
	ULONG idx = tsrc[0] ? 0 : fm_pane_count(), done = 0, skipped = 0, k = 0;
	ULONG total = src_count();
	int err = 0, n, r;

	n = (fm_bat(line, sizeof(line)), fm_bs("Delete "));
	if (total == 1 && src_single(&e)) {
		n = fm_bs("'");
		n = fm_bs((const char *)e.name);
		n = fm_bs("'?");
	} else {
		n = fm_bn((LONG)total);
		n = fm_bs(" items?");
	}
	if (!fm_confirm(win, line, "Drawers are deleted with their contents.",
			"Delete", "Cancel"))
		return;
	busy(1);
	fm_progress_begin(&pr, win, "Deleting", 0, 0);
	{
		ULONG items, bytes;
		if (count_sources(&pr, &items, &bytes))
			err = FM_ERR_CANCEL;
		else
			fm_progress_totals(&pr, items, 0); // the bar goes by items
	}
	while (!err && (r = src_next(&idx, &e, path, 1)) != 0) {
		ULONG fk = tsrc[0] || slist ? k : total - 1 - k;
		k++;
		if (r < 0) {
			err = FM_ERR_NOMEM;
			break;
		}
		err = fm_op_delete(path, 0, &pr);
		if (err == FM_ERR_PROT) {
			n = (fm_bat(line, sizeof(line)), fm_bs("'"));
			n = fm_bs(fm_op_failed_item());
			n = fm_bs("'");
			if (fm_confirm(win, line,
				       "is protected from deletion (d bit).",
				       "Delete anyway", "Skip"))
				err = fm_op_delete(path, 1, &pr);
			else {
				skipped++;
				err = 0;
				continue;
			}
		}
		if (err)
			break;
		if (state.view == FM_CMD_VIEW_LARGE) // its hidden icon goes too
			icon_delete(path, &pr);
		done++;
		snap(&pr, fk);
	}
	bcnt_free();
	fm_progress_end(&pr);
	busy(0);
	drain_main_input();
	report("Deleted", done, total, err, skipped);
	after_op();
}

// Rename the computer root (the name is kept in FileManager.prefs).
static void rename_computer(void) {
	static char name[FM_MAX_NAME];
	int err, n;

	memcpy(name, fm_prefs_computer_name(), FM_MAX_NAME);
	if (!fm_ask_string(win, "Rename", "New name for the computer:", name,
			   FM_MAX_NAME))
		return;
	err = fm_prefs_set_computer_name(name);
	fm_tree_set_root_name(fm_prefs_computer_name());
	fm_tree_draw();
	if (err) {
		n = (fm_bat(op_msg, sizeof(op_msg)), fm_bs("Renamed; not saved ("));
		n = fm_bs(fm_err_text(err));
		fm_bs(")");
	} else {
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Renamed"));
	}
	draw_status();
}

static void cmd_rename(void) {
	static char from[FM_MAX_PATH], to[FM_MAX_PATH], name[FM_MAX_NAME];
	struct fm_entry e;
	int err, i;

	ULONG idx = 0;
	int cut;

	if (!tsrc[0] && !tdir[0] && fm_pane_selected_count() == 0
	    && !cur_path[0]) {
		rename_computer();
		return;
	}
	if (!src_single(&e) || src_next(&idx, &e, from, 0) != 1)
		return;
	for (i = 0; i < FM_MAX_NAME - 1 && e.name[i]; i++)
		name[i] = (char)e.name[i];
	name[i] = 0;
	if (!fm_ask_string(win, "Rename", "New name:", name, FM_MAX_NAME))
		return;
	// Same directory as the item: everything up to its last '/' or ':'.
	for (cut = (int)strlen(from); cut > 0; cut--)
		if (from[cut - 1] == '/' || from[cut - 1] == ':')
			break;
	memcpy(to, from, (unsigned long)cut);
	to[cut] = 0;
	if (fm_path_join(to, to, name))
		return;
	err = fm_op_rename(from, to);
	if (!err && state.view == FM_CMD_VIEW_LARGE) // and its hidden icon
		err = icon_rename(from, to);
	report("Renamed", err ? 0 : 1, 1, err, 0);
	after_op();
}

static void cmd_newdir(void) {
	static char path[FM_MAX_PATH], name[FM_MAX_NAME];
	int err;

	memcpy(name, "Unnamed", 8);
	if (!fm_ask_string(win, "New Drawer", "Name of the new drawer:", name,
			   FM_MAX_NAME))
		return;
	if (fm_path_join(path, dest_dir(), name))
		return;
	err = fm_op_mkdir(path);
	report("Created", err ? 0 : 1, 1, err, 0);
	after_op();
}

// Edit protection bits of the selection. The dialog starts from the first
// selected entry's bits; on OK only the bits the user changed are applied
// to every selected entry, so each keeps its other bits (lossless).
static void cmd_attrs(void) {
	static char path[FM_MAX_PATH], what[40];
	const struct fm_provider_ops *p = fm_provider_for_path(cur_path);
	struct fm_entry e;
	ULONG idx = 0, total = fm_pane_selected_count(), done = 0;
	ULONG before, after, changed, failed = 0;
	int err = 0, fail_err = 0, n;

	if (!p || !p->set_prot || !p->prot_bits) {
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Attributes not supported here"));
		return;
	}
	if (!fm_pane_next_selected(&idx, &e))
		return;
	if (total == 1)
		n = (fm_bat(what, sizeof(what)), fm_bs((const char *)e.name));
	else {
		n = (fm_bat(what, sizeof(what)), fm_bn((LONG)total));
		n = fm_bs(" items (shown: first)");
	}
	before = after = e.prot;
	if (!fm_edit_prot(win, "Attributes", what, p->prot_bits, &after))
		return;
	changed = (before ^ after) & p->prot_bits;
	if (!changed) {
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Attributes unchanged"));
		return;
	}
	// Each item is independent: one that cannot be changed (e.g. a drawer
	// locked by an assign, which AmigaDOS refuses) is skipped, not fatal.
	idx = 0;
	while (fm_pane_next_selected(&idx, &e)) {
		int r;
		if (fm_pane_item_path(idx - 1, path)) {
			err = FM_ERR_NOMEM;
			break;
		}
		r = p->set_prot(path, changed, after, ~after);
		if (r) {
			failed++;
			fail_err = r;
		} else
			done++;
	}
	report2("Changed", done, total, err, failed, fail_err);
	after_op();
}

// ---- clipboard (task 4.4) -------------------------------------------------------
// Cut/Copy put the selection on the Amiga clipboard (fm_clip: source
// provider, directory, names, sizes, protection bits); Paste copies or moves
// those entries into the current directory and re-applies the stored bits.

static void cmd_clip_put(int op) {
	static char dir[FM_MAX_PATH], ipath[FM_MAX_PATH];
	const struct fm_provider_ops *p;
	struct fm_clip_head h;
	struct fm_clip_entry ce;
	struct fm_entry e;
	ULONG idx = 0, records = 0;
	int err, n, i;

	src_dir(dir);
	p = fm_provider_for_path(dir);
	// The clip records one source drawer; search results span many.
	if (!tsrc[0] && fm_pane_in_results()) {
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Clipboard: not from search results - use Copy To"));
		return;
	}

	memset(&h, 0, sizeof(h));
	h.op = (UWORD)op;
	for (i = 0; p && p->name[i] && i < (int)sizeof(h.provider) - 1; i++)
		h.provider[i] = p->name[i];
	for (i = 0; dir[i] && i < FM_MAX_PATH - 1; i++)
		h.dir[i] = dir[i];
	while (src_next(&idx, &e, ipath, 0) > 0) { // sizes first: IFF lengths
		h.count++;
		h.bytes += e.size;
		records += fm_clip_record_size((const char *)e.name);
	}
	err = fm_clip_write_begin(&h, records);
	idx = 0;
	while (!err && src_next(&idx, &e, ipath, 0) > 0) {
		memset(&ce, 0, sizeof(ce));
		for (i = 0; e.name[i] && i < FM_MAX_NAME - 1; i++)
			ce.name[i] = (char)e.name[i];
		ce.prot = e.prot;
		ce.size = e.size;
		ce.is_dir = e.is_dir;
		err = fm_clip_write_entry(&ce);
	}
	if (!err)
		err = fm_clip_write_end();
	if (err) {
		n = (fm_bat(op_msg, sizeof(op_msg)), fm_bs("Clipboard: "));
		fm_bs(fm_err_text(err));
		return;
	}
	n = (fm_bat(op_msg, sizeof(op_msg)), fm_bn((LONG)h.count));
	n = fm_bs(op == FM_CLIP_CUT ? " cut to clipboard" : " copied to clipboard");
	if (fm_clip_internal())
		fm_bs(" (internal)");
}

static void cmd_paste(void) {
	static char src[FM_MAX_PATH], dst[FM_MAX_PATH];
	const char *to = dest_dir();
	const struct fm_provider_ops *pd = fm_provider_for_path(to);
	struct fm_clip_head h;
	struct fm_clip_entry ce;
	struct fm_progress pr;
	ULONG i, done = 0, skipped = 0;
	int err = fm_clip_read_begin(&h), skip_err = 0;

	if (err) {
		fm_clip_read_end();
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs(err == FM_ERR_NOTFOUND ? "Clipboard holds no files"
					      : "Clipboard cannot be read"));
		return;
	}
	if (fm_path_same(h.dir, to)) {
		fm_clip_read_end();
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Paste: this is the drawer they came from"));
		return;
	}
	busy(1);
	fm_progress_begin(&pr, win, h.op == FM_CLIP_CUT ? "Moving" : "Pasting",
			  0, 0);
	{ // counting pass over the clip's entries, then read them again
		ULONG items = 0, bytes = 0;
		bcnt_start(h.count);
		for (i = 0; i < h.count && !err; i++) {
			struct fm_entry e;
			if (fm_clip_read_entry(&ce)) {
				err = FM_ERR_IO;
				break;
			}
			if (fm_path_join(src, h.dir, ce.name) || !entry_of(src, &e)) {
				memset(&e, 0, sizeof(e)); // gone: skipped later
			}
			if (count_entry(&pr, src, &e, &items, &bytes))
				err = FM_ERR_CANCEL;
		}
		fm_clip_read_end();
		if (!err && fm_clip_read_begin(&h))
			err = FM_ERR_IO;
		if (!err)
			fm_progress_totals(&pr, items, bytes);
	}
	for (i = 0; i < h.count && !err; i++) {
		int r;
		if (fm_clip_read_entry(&ce)) {
			err = FM_ERR_IO;
			break;
		}
		if (fm_path_join(src, h.dir, ce.name)
			|| fm_path_join(dst, to, ce.name)) {
			err = FM_ERR_NOMEM;
			break;
		}
		r = h.op == FM_CLIP_CUT ? fm_op_move(src, dst, &pr)
					: fm_op_copy(src, dst, &pr);
		if (r == FM_ERR_EXISTS || r == FM_ERR_NOTFOUND) {
			skipped++; // already there / source gone: skip, go on
			skip_err = r;
			snap(&pr, i);
			continue;
		}
		if (r) {
			err = r;
			break;
		}
		// Re-apply the attributes recorded in the clip (spec: the payload
		// carries them), restricted to what the destination stores.
		if (pd && pd->set_prot && pd->prot_bits)
			pd->set_prot(dst, pd->prot_bits, ce.prot, ~ce.prot);
		done++;
		snap(&pr, i);
	}
	bcnt_free();
	fm_clip_read_end();
	{
		int ferr = fm_op_flush(to); // archives: write the index
		if (!err)
			err = ferr;
	}
	fm_progress_end(&pr);
	busy(0);
	drain_main_input();
	if (h.op == FM_CLIP_CUT && !err && !skipped)
		fm_clip_clear(); // the entries have moved: the clip is spent
	report2(h.op == FM_CLIP_CUT ? "Moved" : "Pasted", done, h.count, err,
		skipped, skip_err);
	after_op();
}

// ---- address toolbar (change address-toolbar) --------------------------------
// One row above the tree and pane: Back, Forward, Up and Refresh buttons
// (drawn here, clicks handled from MOUSEBUTTONS like the tree and pane),
// then a string gadget with the location shown. Return in it goes to the
// typed location; Esc (2.0+ hook, or typed on 1.3) puts the shown one
// back. File > Options > Address Toolbar shows or hides the row.

#define TB_BUTTONS 4
static const UBYTE tb_cmd[TB_BUTTONS] = {
	FM_CMD_BACK, FM_CMD_FORWARD, FM_CMD_UP, FM_CMD_REFRESH
};
static WORD tb_x, tb_y, tb_w, tb_h, tb_bw, tb_fx, tb_fw;
static int tb_pressed = -1;           // the button held down
static UBYTE tb_drawn[TB_BUTTONS];    // enabled state shown (2 = unknown)
static struct Gadget tb_g;            // the location field
static struct StringInfo tb_si;
// No undo buffer: its 1.3 key (Right-Amiga+Q) is our Quit anyway.
static UBYTE tb_buf[FM_MAX_PATH], tb_work[FM_MAX_PATH];
static struct StringExtend tb_sx;
static struct Hook tb_hook;
static int tb_added;                  // tb_g is in the window's list
static int tb_field_active;           // the user is typing in it
#define TB_GADGET_ID 0x7B01

static void tb_setup(void) {
	memset(&tb_si, 0, sizeof(tb_si));
	tb_si.Buffer = tb_buf;
	tb_si.MaxChars = FM_MAX_PATH;
	memset(&tb_g, 0, sizeof(tb_g));
	tb_g.Flags = GFLG_GADGHCOMP;
	tb_g.Activation = GACT_RELVERIFY | GACT_IMMEDIATE;
	tb_g.GadgetType = GTYP_STRGADGET;
	tb_g.SpecialInfo = (APTR)&tb_si;
	tb_g.GadgetID = TB_GADGET_ID;
	fm_string_esc(&tb_g, &tb_si, &tb_sx, &tb_hook, tb_work);
}

// The row's geometry; the tree and pane start below it (*in_y).
static void tb_layout(WORD in_x, WORD *in_y, WORD in_w) {
	if (tb_added) {
		RemoveGadget(win, &tb_g);
		tb_added = 0;
	}
	if (!toolbar_on)
		return;
	tb_x = in_x;
	tb_y = *in_y;
	tb_w = in_w;
	tb_h = (WORD)(ITEM_H + 8);
	tb_bw = (WORD)(FONT_W * 2 + 10);
	tb_fx = (WORD)(tb_x + TB_BUTTONS * (tb_bw + 3) + 4);
	tb_fw = (WORD)(tb_x + tb_w - tb_fx - 2);
	*in_y = (WORD)(*in_y + tb_h + 2);
	if (tb_fw < 4 * FONT_W)
		return; // too narrow for a field (buttons still work)
	tb_g.LeftEdge = (WORD)(tb_fx + 3);
	tb_g.TopEdge = (WORD)(tb_y + 4);
	tb_g.Width = (WORD)(tb_fw - 6);
	tb_g.Height = (WORD)(ITEM_H - 1);
	AddGadget(win, &tb_g, (UWORD)~0);
	tb_added = 1;
}

static void tb_button_box(int k, WORD *x0, WORD *y0, WORD *x1, WORD *y1) {
	*x0 = (WORD)(tb_x + k * (tb_bw + 3));
	*y0 = (WORD)(tb_y + 1);
	*x1 = (WORD)(*x0 + tb_bw - 1);
	*y1 = (WORD)(tb_y + tb_h - 2);
}

static void tb_frame(WORD x0, WORD y0, WORD x1, WORD y1) {
	struct RastPort *rp = win->RPort;
	Move(rp, x0, y0);
	Draw(rp, x1, y0);
	Draw(rp, x1, y1);
	Draw(rp, x0, y1);
	Draw(rp, x0, y0);
}

// A button: frame, then its picture - dotted when it cannot act.
static void tb_draw_button(int k) {
	struct RastPort *rp = win->RPort;
	WORD x0, y0, x1, y1, cx, cy;
	int en = fm_cmd_enabled(tb_cmd[k], &state);

	tb_button_box(k, &x0, &y0, &x1, &y1);
	cx = (WORD)((x0 + x1) / 2);
	cy = (WORD)((y0 + y1) / 2);
	SetAPen(rp, 0);
	RectFill(rp, (WORD)(x0 + 1), (WORD)(y0 + 1), (WORD)(x1 - 1),
		 (WORD)(y1 - 1));
	SetAPen(rp, 1);
	tb_frame(x0, y0, x1, y1);
	if (!en) {
		rp->LinePtrn = 0xAAAA;
		rp->Flags |= FRST_DOT;
		rp->linpatcnt = 15;
	}
	switch (k) {
	case 0: // back: an arrow to the left
	case 1: { // forward: to the right
		WORD s = (WORD)(k ? 1 : -1);
		Move(rp, (WORD)(cx - 5 * s), cy);
		Draw(rp, (WORD)(cx + 5 * s), cy);
		Move(rp, (WORD)(cx + 2 * s), (WORD)(cy - 3));
		Draw(rp, (WORD)(cx + 5 * s), cy);
		Draw(rp, (WORD)(cx + 2 * s), (WORD)(cy + 3));
		break;
	}
	case 2: // up: an arrow pointing up
		Move(rp, cx, (WORD)(cy + 4));
		Draw(rp, cx, (WORD)(cy - 3));
		Move(rp, (WORD)(cx - 4), cy);
		Draw(rp, cx, (WORD)(cy - 3));
		Draw(rp, (WORD)(cx + 4), cy);
		break;
	default: // refresh: an open ring with an arrowhead
		Move(rp, (WORD)(cx + 4), (WORD)(cy - 3));
		Draw(rp, (WORD)(cx - 3), (WORD)(cy - 3));
		Draw(rp, (WORD)(cx - 5), (WORD)(cy - 1));
		Draw(rp, (WORD)(cx - 5), (WORD)(cy + 1));
		Draw(rp, (WORD)(cx - 3), (WORD)(cy + 3));
		Draw(rp, (WORD)(cx + 4), (WORD)(cy + 3));
		Draw(rp, (WORD)(cx + 5), (WORD)(cy + 1));
		Move(rp, (WORD)(cx + 2), (WORD)(cy - 5));
		Draw(rp, (WORD)(cx + 4), (WORD)(cy - 3));
		Draw(rp, (WORD)(cx + 2), (WORD)(cy - 1));
		break;
	}
	rp->LinePtrn = 0xFFFF;
	rp->Flags |= FRST_DOT;
	rp->linpatcnt = 15;
	if (tb_pressed == k) { // held down: shown inverted
		SetDrMd(rp, COMPLEMENT);
		RectFill(rp, (WORD)(x0 + 1), (WORD)(y0 + 1), (WORD)(x1 - 1),
			 (WORD)(y1 - 1));
		SetDrMd(rp, JAM2);
	}
	tb_drawn[k] = (UBYTE)en;
}

// The field shows the location (unless the user is typing in it).
static void tb_set_field(void) {
	const char *s = cur_path[0] ? cur_path : fm_prefs_computer_name();
	int i;
	if (!tb_added)
		return;
	for (i = 0; i < FM_MAX_PATH - 1 && s[i]; i++)
		tb_buf[i] = (UBYTE)s[i];
	tb_buf[i] = 0;
	tb_si.NumChars = (WORD)i;
	tb_si.BufferPos = 0;
	tb_si.DispPos = 0;
	RefreshGList(&tb_g, win, 0, 1);
}

static void draw_toolbar(void) {
	struct RastPort *rp = win->RPort;
	int k;
	if (!toolbar_on)
		return;
	for (k = 0; k < TB_BUTTONS; k++)
		tb_draw_button(k);
	SetAPen(rp, 1);
	if (tb_added) // the field's frame
		tb_frame(tb_fx, (WORD)(tb_y + 1), (WORD)(tb_fx + tb_fw - 1),
			 (WORD)(tb_y + tb_h - 2));
	Move(rp, tb_x, (WORD)(tb_y + tb_h)); // the line under the row
	Draw(rp, (WORD)(tb_x + tb_w - 1), (WORD)(tb_y + tb_h));
	if (!tb_field_active)
		tb_set_field();
}

// After a navigation or a change of state: buttons whose state changed,
// and the field.
static void tb_update(void) {
	int k;
	if (!toolbar_on || !win)
		return;
	for (k = 0; k < TB_BUTTONS; k++)
		if (tb_drawn[k] != fm_cmd_enabled(tb_cmd[k], &state))
			tb_draw_button(k);
	if (!tb_field_active)
		tb_set_field();
}

// Which button is at (x, y), or -1.
static int tb_button_at(WORD x, WORD y) {
	int k;
	if (!toolbar_on)
		return -1;
	for (k = 0; k < TB_BUTTONS; k++) {
		WORD x0, y0, x1, y1;
		tb_button_box(k, &x0, &y0, &x1, &y1);
		if (x >= x0 && x <= x1 && y >= y0 && y <= y1)
			return k;
	}
	return -1;
}

// ---- going to locations: Back, Forward, Up, a typed path ---------------------

static int dispatch(int cmd);

// Show where the tree can reveal path ("" = the computer root): 1 if it
// exists. Quiet: no requester for a missing disk.
static int show_location(const char *path) {
	const struct fm_provider_ops *p;
	struct fm_entry e;
	APTR old;
	int ok;
	if (!path[0]) {
		fm_tree_select_node(0);
		return 1;
	}
	old = fm_sys_quiet();
	p = fm_provider_for_path(path);
	ok = p && p->stat(path, &e) == 0 && fm_tree_reveal(path);
	fm_sys_loud(old);
	return ok;
}

static void go_history(int dir) {
	static char where[FM_MAX_PATH];
	const char *p;
	op_msg[0] = 0; // an old message would hide where we are now
	while ((p = fm_hist_peek(dir)) != 0) {
		memcpy(where, p, strlen(p) + 1);
		if (show_location(where)) {
			fm_hist_move(dir);
			nav_from_hist = 1;
			fm_tree_draw();
			navigate();
			nav_from_hist = 0;
			return;
		}
		fm_hist_drop(dir); // gone: skip it
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs(where[0] ? where : "?"),
		 fm_bs(" is no longer available"));
	}
	sync_menus();
	tb_update();
	draw_status();
}

// A location typed into the field: its volume path in the tree and pane;
// a file shows its drawer with the file selected.
static void go_typed(const char *text) {
	static char full[FM_MAX_PATH], parent[FM_MAX_PATH];
	const struct fm_provider_ops *p;
	struct fm_entry e;
	const char *t = text;
	int ok = 0, l, cut;
	APTR old;

	while (*t == ' ')
		t++;
	op_msg[0] = 0;
	if (!*t || fm_name_cmp(t, fm_prefs_computer_name()) == 0) {
		fm_tree_select_node(0);
		fm_tree_draw();
		navigate();
		return;
	}
	busy(1);
	if (fm_provider_canonical(t, full) == 0) {
		old = fm_sys_quiet();
		if (fm_tree_reveal(full)) {
			ok = 1;
		} else { // perhaps a file: its drawer
			l = (int)strlen(full);
			for (cut = l - 1; cut > 0 && full[cut] != '/' && full[cut] != ':';
			     cut--)
				;
			if (cut > 0 && cut < l - 1) {
				memcpy(parent, full, (unsigned long)cut + 1);
				parent[full[cut] == ':' ? cut + 1 : cut] = 0;
				p = fm_provider_for_path(full);
				if (p && p->stat(full, &e) == 0 && !e.is_dir
				    && fm_tree_reveal(parent))
					ok = 2;
			}
		}
		fm_sys_loud(old);
	}
	if (!ok) {
		busy(0);
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Not found: "), fm_bs(t));
		draw_status();
		return; // the field keeps what was typed
	}
	fm_tree_draw();
	navigate();
	if (ok == 2) // the file, once the listing is in
		fm_pane_select_when_loaded(full + cut + 1);
}

// ---- drag & drop (task 4.5) ---------------------------------------------------
// Pressing on a pane item starts a drag (it is selected first if it was
// not; the pane marks the item under the pointer with an "X"). While the
// button is held the window asks Intuition for MOUSEMOVE (ReportMouse);
// SELECTUP ends the drag. Releasing on the starting item without moving
// is a plain click. Dropping on a visible tree node copies straight there; dropping
// anywhere else enters the select-source -> choose-destination flow
// (design D6, same as Copy To...). Dragging near a pane edge scrolls the
// listing; dragging near a tree edge scrolls the tree and boxes the node
// under the pointer.

// ---- divider between tree and pane -------------------------------------------
// Pressing on the divider and dragging moves it: a complemented line
// follows the pointer; the release lays the window out again and keeps the
// new share of the width (FileManager.prefs, saved at exit).

static int splitting; // the divider is being dragged
static WORD split_x;  // where its line is drawn now

static int on_divider(WORD mx, WORD my) {
	return mx >= div_x - 2 && mx <= div_x + 3 && my >= tree_y
	       && my < status_y - 3;
}

static void split_line(void) {
	struct RastPort *rp = win->RPort;
	UBYTE mode = rp->DrawMode;
	SetDrMd(rp, COMPLEMENT);
	Move(rp, split_x, tree_y);
	Draw(rp, split_x, (WORD)(status_y - 4));
	SetDrMd(rp, mode);
}

static WORD split_clamp(WORD mx) {
	WORD lo = (WORD)(tree_x + tree_w_min() + 2);
	WORD hi = (WORD)(tree_x + tree_w_max() + 2);
	return mx < lo ? lo : mx > hi ? hi : mx;
}

static void split_begin(void) {
	splitting = 1;
	split_x = div_x;
	ReportMouse(TRUE, win);
	split_line();
}

static void split_move(WORD mx) {
	WORD x = split_clamp(mx);
	if (x == split_x)
		return;
	split_line(); // erase
	split_x = x;
	split_line();
}

static void split_end(void) {
	WORD w = (WORD)(split_x - 2 - tree_x);
	split_line();
	splitting = 0;
	ReportMouse(FALSE, win);
	if (w == tree_w)
		return;
	fm_prefs_set_split((UWORD)(((ULONG)w * 1000 + inner_w() / 2) / inner_w()));
	clear_interior();
	layout();
	draw_all();
}

static int dragging;   // a drag is in progress
static int banding;    // a rubber-band selection is in progress

// ---- disks inserted and removed (change volume-events) ------------------------
// Intuition reports disk changes (IDCMP_DISKINSERTED/REMOVED); the volume
// list is then merged into the tree at once and again over the next
// seconds (fm_volwatch: the DOS volume appears only once the disk has been
// read). Reading the DOS list touches no disk. A volume that went away
// from under the pane sends it to the computer root, so nothing asks for
// the missing disk ("Please insert volume ..."). Not during a drag, band
// or divider move: the check waits until it ends.
static int vol_pending;

static void volume_check(void) {
	static char added[FM_MAX_NAME], removed[FM_MAX_NAME];
	int r;

	if (dragging || banding || splitting) {
		vol_pending = 1;
		return;
	}
	vol_pending = 0;
	r = fm_tree_refresh_volumes(added, removed);
	if (!r)
		return;
	if (removed[0])
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Disk removed: "),
		 fm_bs(removed), fm_bs(":"));
	else if (added[0])
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Disk inserted: "),
		 fm_bs(added), fm_bs(":"));
	if ((r & 2) || !cur_path[0])
		navigate(); // the computer root lists the volumes
	else
		draw_status();
	fm_tree_draw();
}
static int drag_moved; // the pointer left the origin item

// ---- drag feedback (change drag-feedback) -------------------------------------
// While the pointer moves, what a release there would do is worked out the
// same way the release does it (drag_resolve): a picture beside the
// pointer (fm_dragimg; the pointer itself is left alone) shows the entry
// count and a "+" for a copy, the status line names the operation and
// destination. The destination is resolved only
// when the thing under the pointer changes (a Workbench window means
// asking Workbench for its drawers), copy or move again when Shift/Ctrl
// change (decide_move may Lock both paths).
enum { DT_NONE, DT_OWN, DT_OTHER, DT_WB, DT_WB_NO, DT_SAME };
struct dkey {    // what is under the pointer:
	char what;   // 'O' another File Manager, 'W' another window,
		     // 'T' tree node, 'P' pane item (id -1: empty), 'N' none
	LONG id;
	APTR w;
};
#define DRAG_QUAL (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT | IEQUALIFIER_CONTROL)
static ULONG drag_n;               // entries carried
static char drag_src[FM_MAX_PATH]; // the first one: decide_move's source
static struct dkey drag_key;       // last resolved ...
static int drag_kind;              // ... its DT_ result
static char drag_dest[FM_MAX_PATH];
static const char *drag_why;
static UWORD drag_q;               // Shift/Ctrl when last decided
static int drag_fb;                // the feedback is shown
static WORD drag_mx, drag_my;      // last pointer position

// What is under window point (mx, my): cheap, no disk or Workbench call.
static void drag_key_at(WORD mx, WORD my, struct dkey *k) {
	WORD sx = (WORD)(win->LeftEdge + mx), sy = (WORD)(win->TopEdge + my);
	UWORD node;

	k->id = 0;
	k->w = 0;
	if ((k->id = fm_ipc_window_at(sx, sy)) != 0) {
		k->what = 'O';
		return;
	}
	k->w = fm_wb_window_at(sx, sy);
	if (k->w && k->w != (APTR)win) {
		k->what = 'W';
		return;
	}
	k->w = 0;
	if ((node = fm_tree_hit(mx, my)) != FM_TREE_NO_NODE) {
		k->what = 'T';
		k->id = node;
	} else if (mx >= pane_x && fm_pane_in_area(mx, my)) {
		k->what = 'P';
		k->id = fm_pane_item_at(mx, my);
	} else
		k->what = 'N';
}

// Where a release over k would put the entries: DT_OWN / DT_WB with dest
// set, DT_WB_NO with *why, DT_OTHER (that window decides), DT_SAME (the
// drawer they are in), DT_NONE.
static int drag_resolve(const struct dkey *k, WORD mx, WORD my, char *dest,
			const char **why) {
	dest[0] = 0;
	switch (k->what) {
	case 'O':
		return DT_OTHER;
	case 'W': {
		int r = fm_wb_drawer_at((WORD)(win->LeftEdge + mx),
					(WORD)(win->TopEdge + my), dest, why);
		if (r < 0)
			return DT_WB_NO;
		if (!r)
			return DT_NONE; // not a Workbench window
		break;
	}
	case 'T':
		fm_tree_node_path((UWORD)k->id, dest);
		break;
	case 'P': {
		// Onto a drawer (or archive) that is not one of the dragged
		// items; anywhere else in the pane - back where they came from
		// - nothing happens (as in Windows). The listing knows drawers
		// (and, on enhanced systems, archives) without a disk access.
		struct fm_entry de;
		const struct fm_provider_ops *dp;
		int l, kind;
		if (k->id < 0 || fm_pane_is_selected((ULONG)k->id)
		    || fm_pane_item_path((ULONG)k->id, dest)) {
			dest[0] = 0;
			return DT_NONE;
		}
		l = (int)strlen(dest);
		kind = fm_pane_item_kind((ULONG)k->id);
		if (kind < 0) { // not cached: ask the provider
			dp = fm_provider_for_path(dest);
			if (dp && !dp->stat(dest, &de) && de.is_dir)
				kind = 1;
		}
		if (kind == 1)
			; // a drawer: into it
		else if ((kind == 2 || fm_provider_browsable(dest))
			 && l < FM_MAX_PATH - 1) {
			dest[l] = '/'; // an archive: into it
			dest[l + 1] = 0;
		} else {
			dest[0] = 0; // a file: no drop target
			return DT_NONE;
		}
		break;
	}
	default:
		return DT_NONE;
	}
	if (!dest[0])
		return DT_NONE;
	if (fm_path_same(dest, cur_path))
		return DT_SAME;
	return k->what == 'W' ? DT_WB : DT_OWN;
}

// "Copy 3 items to " + dest, the destination shortened from the left so
// the whole line fits in op_msg.
static void drag_say(int copy, const char *dest) {
	int n, room, l = (int)strlen(dest);
	n = (fm_bat(op_msg, sizeof(op_msg)), fm_bs(copy ? "Copy " : "Move "));
	n = fm_bn((LONG)drag_n);
	n = fm_bs(drag_n == 1 ? " item to " : " items to ");
	room = (int)sizeof(op_msg) - 1 - n;
	if (l > room && room > 3) {
		fm_bs("...");
		fm_bs(dest + l - (room - 3));
	} else
		fm_bs(dest);
}

// Pointer and status line for the pointer at (drag_mx, drag_my) with the
// qualifiers qual.
static void drag_feedback(UWORD qual) {
	struct dkey k;
	int copy = 0;

	qual &= DRAG_QUAL;
	drag_key_at(drag_mx, drag_my, &k);
	if (!drag_fb || k.what != drag_key.what || k.id != drag_key.id
	    || k.w != drag_key.w) {
		drag_key = k;
		drag_why = "";
		drag_kind = drag_resolve(&k, drag_mx, drag_my, drag_dest,
					 &drag_why);
	} else if (qual == drag_q)
		return; // nothing changed
	drag_q = qual;
	switch (drag_kind) {
	case DT_OWN:
	case DT_WB:
		copy = !decide_move(qual, drag_src, drag_dest);
		drag_say(copy, drag_dest);
		break;
	case DT_OTHER: // that window picks the drawer: only the keys tell
		copy = !(qual & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT))
		       && (qual & IEQUALIFIER_CONTROL);
		(fm_bat(op_msg, sizeof(op_msg)),
		 fm_bs(copy ? "Copy to File Manager "
			    : qual ? "Move to File Manager "
				   : "Drop on File Manager "),
		 fm_bn(drag_key.id));
		break;
	case DT_WB_NO:
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Drop: "), fm_bs(drag_why));
		break;
	case DT_SAME:
		(fm_bat(op_msg, sizeof(op_msg)),
		 fm_bs("Source and destination are the same"));
		break;
	default:
		(fm_bat(op_msg, sizeof(op_msg)), fm_bn((LONG)drag_n),
		 fm_bs(drag_n == 1 ? " item: drop on a drawer"
				   : " items: drop on a drawer"));
	}
	fm_dragimg_show(win, drag_n, copy);
	drag_fb = 1;
	draw_status();
}

// A drag starts: what is carried, for the feedback.
static void drag_begin(void) {
	ULONG ix = 0;
	struct fm_entry e;

	drag_n = fm_pane_selected_count();
	drag_src[0] = 0;
	if (fm_pane_next_selected(&ix, &e))
		fm_pane_item_path(ix - 1, drag_src);
	drag_fb = 0;
}

static void drag_end_visual(void) {
	if (dragging)
		ReportMouse(FALSE, win); // MOUSEMOVE only while dragging
	fm_pane_drag_cancel();
	fm_tree_hover(FM_TREE_NO_NODE);
	fm_dragimg_hide();
	if (drag_fb)
		op_msg[0] = 0; // the drag's message: the normal status returns
	drag_fb = 0;
	dragging = 0;
	drag_moved = 0;
}

// One MOUSEMOVE while dragging: X marker, pane/tree auto-scroll near the
// edges, hover box on tree nodes (the tree only, per the spec), and once
// the pointer has left the item it started on, the drag feedback.
static void drag_move(WORD mx, WORD my, UWORD qual) {
	int scrolled = 0;

	if (mx >= pane_x) {
		scrolled = fm_pane_drag_scroll(my);
		if (fm_pane_drag_move(mx, my))
			drag_moved = 1;
		fm_tree_hover(FM_TREE_NO_NODE);
	} else if (mx < div_x) {
		drag_moved = 1; // leaving the pane is a drag by definition
		if (fm_tree_drag_scroll(my)) // tree scrolled near its edges
			scrolled = 1;
		fm_tree_hover(fm_tree_hit(mx, my));
	} else
		fm_tree_hover(FM_TREE_NO_NODE);
	if (scrolled)
		fm_tree_draw();
	drag_mx = mx;
	drag_my = my;
	if (drag_moved) {
		drag_feedback(qual);
		fm_dragimg_move(win); // the picture follows the pointer
	}
}

// Release: on a tree node, or a drawer/archive in the pane, the selection
// is copied or moved there (decide_move: Shift moves, Ctrl copies, else
// the same volume moves); released anywhere else nothing happens.
static void modal(int on);

// ---- drops between File Manager windows (fm_ipc) -------------------------------

// The selection's full paths, NUL-separated, to another instance.
static void send_selection(int to, WORD sx, WORD sy, UWORD qual) {
	static char path[FM_MAX_PATH];
	struct fm_entry e;
	ULONG idx = 0, size = 0;
	UWORD count = 0;
	char *buf;
	int n, r;

	while (fm_pane_next_selected(&idx, &e) && count < 0xFFFF)
		if (fm_pane_item_path(idx - 1, path) == 0) {
			size += strlen(path) + 1;
			count++;
		}
	if (!count)
		return;
	buf = (char *)AllocMem(size, MEMF_PUBLIC);
	r = -1;
	if (buf) {
		ULONG at = 0;
		idx = 0;
		while (fm_pane_next_selected(&idx, &e) && at < size)
			if (fm_pane_item_path(idx - 1, path) == 0) {
				ULONG l = strlen(path) + 1;
				if (at + l > size)
					break;
				memcpy(buf + at, path, l);
				at += l;
			}
		r = fm_ipc_send_drop(sx, sy, buf, size, count, qual);
		FreeMem(buf, size);
	}
	if (r > 0) {
		n = (fm_bat(op_msg, sizeof(op_msg)), fm_bn((LONG)count));
		n = fm_bs(count == 1 ? " item sent to File Manager "
				      : " items sent to File Manager ");
		fm_bn(r);
	} else {
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs(r < 0 ? "Drop: not enough memory"
						       : "Drop: that window has closed"));
	}
	draw_status();
}

// Items dropped here from another File Manager window (from = its number)
// or from Workbench (from = 0, wb = 1): copied or moved (decide_move)
// into the tree node or pane drawer under the drop point, else into the
// drawer shown.
static void receive_drop(WORD x, WORD y, UWORD count, const char *paths,
			 UWORD qual, int from, int wb) {
	int move;
	static char dest[FM_MAX_PATH];
	struct fm_entry e;
	const struct fm_provider_ops *p;
	UWORD node;
	LONG it;
	int l;

	if (!count)
		return;
	memcpy(dest, cur_path, FM_MAX_PATH);
	if ((node = fm_tree_hit(x, y)) != FM_TREE_NO_NODE) {
		fm_tree_node_path(node, dest);
	} else if ((it = fm_pane_item_at(x, y)) >= 0
		   && fm_pane_item_path((ULONG)it, dest) == 0) {
		p = fm_provider_for_path(dest);
		l = (int)strlen(dest);
		if (p && !p->stat(dest, &e) && e.is_dir)
			; // a drawer: into it
		else if (fm_provider_browsable(dest) && l < FM_MAX_PATH - 1) {
			dest[l] = '/'; // an archive: into it
			dest[l + 1] = 0;
		} else
			memcpy(dest, cur_path, FM_MAX_PATH); // a file: beside it
	}
	if (!dest[0] || fm_pane_in_results()) {
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Drop items on a drawer"));
		draw_status();
		return;
	}
	{ // dropped where they already are: nothing to do
		static char from_dir[FM_MAX_PATH];
		parent_of(paths, from_dir);
		if (fm_path_same(from_dir, dest)) {
			(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Source and destination are the same"));
			draw_status();
			return;
		}
	}
	move = decide_move(qual, paths, dest);
	WindowToFront(win);
	ActivateWindow(win);
	fm_find_stop();
	slist = paths;
	slist_n = count;
	with_icons = wb;
	notify_wb = wb && move ? 2 : 0;
	modal(1);
	run_transfer(move, dest);
	modal(0);
	with_icons = notify_wb = 0;
	slist = 0;
	slist_n = 0;
	if (move && from)
		fm_ipc_send_refresh(from); // its listing lost the moved items
}

static void drag_drop(WORD mx, WORD my, UWORD qual) {
	static char dest[FM_MAX_PATH], first[FM_MAX_PATH];
	struct dkey k;
	const char *why = "";
	struct fm_entry e;
	ULONG ix = 0;
	int kind, move;

	drag_key_at(mx, my, &k);
	kind = drag_resolve(&k, mx, my, dest, &why);
	drag_end_visual();
	switch (kind) {
	case DT_OTHER: // released over another File Manager window
		send_selection((int)k.id, (WORD)(win->LeftEdge + mx),
			       (WORD)(win->TopEdge + my), qual);
		return;
	case DT_WB_NO:
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Drop: "), fm_bs(why));
		draw_status();
		return;
	case DT_SAME:
		(fm_bat(op_msg, sizeof(op_msg)),
		 fm_bs("Source and destination are the same"));
		draw_status();
		return;
	case DT_NONE: // nothing to drop on there: the drag is just over
		draw_status();
		return;
	}
	if (!fm_pane_next_selected(&ix, &e) || fm_pane_item_path(ix - 1, first))
		return;
	// copy or move by the same rules as drops from other windows
	move = decide_move(qual, first, dest);
	if (kind == DT_WB) { // released over a Workbench drawer window
		// Workbench shows what arrived (and, after a move, what left a
		// drawer it may have open too)
		notify_wb = move ? 3 : 1;
		with_icons = 1; // Workbench shows objects by their icons
		run_transfer(move, dest);
		notify_wb = with_icons = 0;
	} else
		run_transfer(move, dest);
}

// ---- destination picking (copy/move) -----------------------------------------
// Copy To / Move To ask for the destination in a drawer picker (a dialog
// with Parent, OK and Cancel). It starts where the last one ended this
// session, else at the current drawer.

static char last_dest[FM_MAX_PATH];

static void cmd_copy_to(int move) {
	static char what[64], dest[FM_MAX_PATH];
	struct fm_entry e;
	int n, r;

	static char from[FM_MAX_PATH];
	n = (fm_bat(what, sizeof(what)), fm_bs(move ? "Move " : "Copy "));
	if (src_single(&e))
		n = fm_bs((const char *)e.name);
	else {
		n = fm_bn((LONG)src_count());
		n = fm_bs(" items");
	}
	fm_bs(" to:");
	memcpy(dest, last_dest[0] ? last_dest : cur_path, FM_MAX_PATH);
	r = fm_pick_drawer(win, move ? "Move To" : "Copy To", what,
			   move ? "Move" : "Copy", dest);
	op_msg[0] = 0;
	if (r < 0) {
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Not enough memory for the list"));
	} else if (r > 0) {
		memcpy(last_dest, dest, FM_MAX_PATH);
		src_dir(from);
		if (fm_path_same(dest, from))
			(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Source and destination are the same"));
		else {
			run_transfer(move, dest);
			return;
		}
	}
	draw_status();
}

// ---- context menu ---------------------------------------------------------------

// Grouped like a Windows context menu; FM_CMD_NONE is a separator line.
static const UBYTE ctx_cmds[] = {
	FM_CMD_OPEN, FM_CMD_NONE,
	FM_CMD_CUT, FM_CMD_CLIPCOPY, FM_CMD_PASTE, FM_CMD_NONE,
	FM_CMD_COPY, FM_CMD_MOVE, FM_CMD_NONE,
	FM_CMD_RENAME, FM_CMD_DELETE, FM_CMD_NEWDIR, FM_CMD_NONE,
	FM_CMD_PACK, FM_CMD_PACK2, FM_CMD_PACK3, FM_CMD_TEST, FM_CMD_NONE,
	FM_CMD_CLI_HERE, FM_CMD_NONE,
	FM_CMD_ATTRS, FM_CMD_PROPS };
#define CTX_N ((int)sizeof(ctx_cmds))

static int dispatch(int cmd);

// MENUVERIFY makes Intuition wait for our reply before it handles ANY
// further input - system wide, also when the right button goes down over
// another program's window. While a command, dialog or popup runs, our
// main loop is not there to reply, and the whole machine's input would
// freeze. So MENUVERIFY is only on while the main loop is waiting.
static ULONG idcmp_base;

static void modal(int on) {
	if (win)
		ModifyIDCMP(win, on ? idcmp_base & ~IDCMP_MENUVERIFY : idcmp_base);
}

// Right button over the pane: act on the item under the pointer (selecting
// it alone if it was not part of the selection), then pop up the commands.
static int context_menu(WORD mx, WORD my) {
	static const char *labels[CTX_N];
	static UBYTE shown[CTX_N];
	UBYTE enabled[CTX_N];
	LONG item = fm_pane_item_at(mx, my);
	int i, n, pick;

	if (!pane_focus) {
		pane_focus = 1;
		fm_pane_set_focus(1);
	}
	if (item >= 0 && !fm_pane_is_selected((ULONG)item))
		fm_pane_click(mx, my, 0);
	selection_changed();
	// Only what applies: unavailable commands are left out (not shown
	// ghosted), and so is a separator with nothing left between it and
	// the previous one (no line at the top, bottom or twice in a row).
	for (i = 0, n = 0; i < CTX_N; i++) {
		if (ctx_cmds[i] == FM_CMD_NONE) {
			if (n && shown[n - 1] != FM_CMD_NONE)
				shown[n++] = FM_CMD_NONE;
		} else if (fm_cmd_enabled(ctx_cmds[i], &state)) {
			shown[n++] = ctx_cmds[i];
		}
	}
	if (n && shown[n - 1] == FM_CMD_NONE)
		n--;
	if (!n)
		return 0;
	for (i = 0; i < n; i++) {
		labels[i] = shown[i] == FM_CMD_NONE ? 0 : cmd_label(shown[i]);
		enabled[i] = (UBYTE)(shown[i] != FM_CMD_NONE); // 0 = a line
	}
	modal(1);
	pick = fm_popup(win, (WORD)(win->LeftEdge + mx),
			(WORD)(win->TopEdge + my), labels, enabled, n);
	modal(0);
	return pick >= 0 && shown[pick] != FM_CMD_NONE ? dispatch(shown[pick]) : 0;
}

// ---- Open / type associations (task 5.3) ------------------------------------------
// Drawers open in the pane (the tree follows). A file some provider other
// than the default claims (an archive) is browsed through that provider.
// Anything else opens the Workbench way, from its .info icon (tool: run it;
// project: its default tool), or else with a command the user names.
// Opening an X.info file acts on the icon itself, as Workbench does: a
// project icon needs no data file (Prefs/Pointer), a drawer or disk icon
// opens that drawer or volume.

static int ends_with_ci(const char *s, const char *tail) {
	int ls = (int)strlen(s), lt = (int)strlen(tail), i;
	if (lt > ls)
		return 0;
	for (i = 0; i < lt; i++) {
		char a = s[ls - lt + i], b = tail[i];
		if (a >= 'A' && a <= 'Z')
			a = (char)(a + 32);
		if (a != b)
			return 0;
	}
	return 1;
}

static void open_drawer(const char *path) {
	fm_find_stop();
	if (fm_tree_reveal(path)) {
		fm_tree_draw();
		navigate();
	} else {
		int n = (fm_bat(op_msg, sizeof(op_msg)), fm_bs("Open: cannot find "));
		fm_bs(path);
	}
}

static void run_for(const char *path, const char *cmd) {
	static char dir[FM_MAX_PATH];
	int cut, err, n;
	// The program starts in the file's drawer.
	for (cut = (int)strlen(path); cut > 0; cut--)
		if (path[cut - 1] == '/' || path[cut - 1] == ':')
			break;
	memcpy(dir, path, (unsigned long)cut);
	dir[cut] = 0;
	if (cut > 0 && dir[cut - 1] == '/')
		dir[cut - 1] = 0;
	err = fm_shell_run(dir, cmd);
	n = (fm_bat(op_msg, sizeof(op_msg)), fm_bs(err ? "Open: " : "Started "));
	fm_bs(err ? fm_shell_why() : cmd);
}

static void cmd_open(void) {
	static char path[FM_MAX_PATH], cmd[2 * FM_MAX_PATH], with[FM_MAX_PATH];
	static char q[FM_MAX_PATH + 4], ipath[FM_MAX_PATH];
	const char *lp = path; // the path whose icon counts
	struct fm_entry e;
	ULONG idx = 0;
	int a, n;

	if (!fm_pane_next_selected(&idx, &e) || fm_pane_item_path(idx - 1, path))
		return;
	if (e.is_dir) {
		open_drawer(path);
		return;
	}
	{ // Icons and programs need a real disk file (not archive contents).
		const struct fm_provider_ops *fp = fm_provider_for_path(path);
		if (!fp || !(fp->attributes & FM_ATTR_NATIVE)) {
			(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Open: copy it out of the archive first"));
			return;
		}
	}
	if (fm_provider_browsable(path)) {
		// An archive: its contents are the location "<file>/" (the tree
		// shows it as a node, so it opens like a drawer).
		int l = (int)strlen(path);
		if (l < FM_MAX_PATH - 1) {
			path[l++] = '/';
			path[l] = 0;
			open_drawer(path);
		}
		return;
	}
	{ // X.info: open the icon's object the Workbench way, not the file
		int ln = (int)strlen(path);
		if (ln > 5 && ends_with_ci(path, ".info")
		    && path[ln - 6] != '/' && path[ln - 6] != ':') {
			memcpy(ipath, path, (unsigned long)(ln - 5));
			ipath[ln - 5] = 0;
			lp = ipath;
		}
	}
	// Workbench 3.5+: let Workbench open it, exactly as a double-click
	// there would (tool types, default tool, DefIcons).
	if (fm_wb_open_object(lp)) {
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Opened "));
		fm_bs(lp);
		return;
	}
	a = fm_assoc_lookup(lp, cmd, sizeof(cmd));
	if (a == FM_ASSOC_TOOL || a == FM_ASSOC_PROJECT) {
		run_for(lp, cmd);
		return;
	}
	if (lp != path && a == FM_ASSOC_DRAWER) {
		open_drawer(lp);
		return;
	}
	if (lp != path && a == FM_ASSOC_DISK) {
		int i = 0;
		while (lp[i] && lp[i] != ':')
			i++;
		if (lp[i] == ':') {
			ipath[i + 1] = 0; // ipath == lp: keep "Volume:"
			open_drawer(ipath);
			return;
		}
	}
	if (a == FM_ASSOC_DRAWER || a == FM_ASSOC_DISK)
		a = FM_ASSOC_NONE; // a plain file with a drawer icon: just ask
	// No usable icon (or no icon.library on a bare 1.3 boot): ask.
	if (!with[0]) {
		const struct fm_provider_ops *sp = fm_provider_for_path("SYS:");
		struct fm_entry se;
		if (sp && sp->stat("SYS:Utilities/More", &se) == 0)
			memcpy(with, "SYS:Utilities/More", 19);
	}
	if (!fm_ask_string(win, "Open With",
			   a == FM_ASSOC_NOLIB ? "No icon.library - open with:"
					       : "No icon - open it with:",
			   with, FM_MAX_PATH))
		return;
	{ // only printable text counts: nothing to run means nothing to do
		int i, real = 0;
		for (i = 0; with[i]; i++)
			if ((UBYTE)with[i] > ' ')
				real = 1;
			else if ((UBYTE)with[i] < ' ')
				with[i] = ' '; // tabs etc. typed into the field
		if (!real) {
			(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Open: no command given"));
			with[0] = 0;
			return;
		}
	}
	n = (fm_bat(cmd, sizeof(cmd)), fm_bs(with));
	n = fm_bs(" ");
	fm_bs(fm_assoc_quote(path, q, sizeof(q)));
	run_for(path, cmd);
}

// ---- archives (task 6.3, change lha-provider) ---------------------------------------
// Both commands only ask the provider layer: an archive is any file some
// provider browses as "<file>/", and a new one is made by copying into
// "<name>/" where a provider claims that location. Each create command
// belongs to one archive provider (pack_setup); the default name and the
// hint use the extension that provider declares (archive_ext).

static void cmd_pack(int slot) {
	static char name[FM_MAX_NAME], path[FM_MAX_PATH], file[FM_MAX_PATH];
	static char prompt[40], hint[48], title[24];
	const struct fm_provider_ops *p = fm_provider_archiver(slot);
	const char *ext = p ? p->archive_ext : 0;
	struct fm_entry e;
	int l, n;

	if (!state.has_dir || !ext)
		return;
	// The command's label without its "...": "Create LHA".
	n = (fm_bat(title, sizeof(title)), fm_bs(pack_label[slot]));
	if (n > 3)
		title[n - 3] = 0;
	// "Archive" + this format's extension, unless the last name typed
	// already has it.
	if (!name[0] || !ends_with_ci(name, ext)) {
		n = (fm_bat(name, sizeof(name)), fm_bs("Archive"));
		fm_bs(ext);
	}
	n = (fm_bat(prompt, sizeof(prompt)), fm_bs("Archive name ("));
	n = fm_bs(ext);
	fm_bs("):");
	if (!fm_ask_string(win, title, prompt, name, FM_MAX_NAME))
		return;
	if (fm_path_join(file, cur_path, name)) {
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs(title), fm_bs(": name too long"));
		return;
	}
	p = fm_provider_for_path(file);
	if (p && p->stat(file, &e) == 0) {
		n = (fm_bat(op_msg, sizeof(op_msg)), fm_bs(title), fm_bs(": "));
		n = fm_bs(name);
		fm_bs(" already exists");
		return;
	}
	l = (int)strlen(file);
	if (l >= FM_MAX_PATH - 1)
		return;
	memcpy(path, file, (unsigned long)l);
	path[l] = '/';
	path[l + 1] = 0;
	// The name must make this command's provider claim "<name>/" (a
	// ".zip" name in Create LHA would make a ZIP).
	p = fm_provider_for_path(path);
	if (!p || p != fm_provider_archiver(slot)) {
		n = (fm_bat(hint, sizeof(hint)), fm_bs(title), fm_bs(": name it *"));
		fm_bs(ext);
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs(hint));
		return;
	}
	fm_find_stop(); // search results hold directory handles
	run_batch(0, path, "Packing", "Packed", file);
}

static void cmd_test(void) {
	static char path[FM_MAX_PATH];
	struct fm_progress pr;
	struct fm_entry e;
	ULONG idx = 0, files = 0;
	const char *bad;
	int err, l, n;

	if (!fm_pane_next_selected(&idx, &e) || fm_pane_item_path(idx - 1, path))
		return;
	l = (int)strlen(path);
	if (e.is_dir || !fm_provider_browsable(path) || l >= FM_MAX_PATH - 1) {
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Test: not an archive"));
		return;
	}
	path[l] = '/';
	path[l + 1] = 0;
	fm_find_stop();
	busy(1);
	fm_progress_begin(&pr, win, "Testing", 0, 0);
	err = fm_op_test(path, &files, &pr);
	fm_progress_end(&pr);
	busy(0);
	drain_main_input();
	if (!err) {
		n = (fm_bat(op_msg, sizeof(op_msg)), fm_bs("Test OK: "));
		n = fm_bn((LONG)files);
		fm_bs(" files intact");
	} else {
		// The entry it stopped at, as a path inside the archive.
		bad = fm_op_failed_item();
		if (strlen(bad) > (unsigned long)l + 1)
			bad += l + 1;
		else // the archive itself (not an archive, no directory)
			bad = (const char *)e.name;
		n = (fm_bat(op_msg, sizeof(op_msg)), fm_bs("Test: "));
		n = fm_bs(bad);
		n = fm_bs(" - ");
		fm_bs(fm_err_text(err));
	}
	draw_status();
}

// ---- Properties ------------------------------------------------------------------
// A card like Windows Explorer's Properties: for a file its type, what
// opens it, sizes, date and protection; for drawers (and a selection of
// several items) the totals of everything inside, counted live; for a
// volume its capacity, used and free space. Provider-neutral: sizes come
// from fm_entry (size, disk_size), totals from fm_tally, space from
// volinfo, "what opens it" from the icon (native locations only).

// "1.2M (1258291 bytes)"; below 1K just "512 bytes".
static void fmt_bytes(char *b, int max, ULONG v) {
	int n = (fm_bat(b, max), fm_bsize(v, 1));
	if (v >= 1024) {
		n = fm_bs(" (");
		n = fm_bn((LONG)v);
		fm_bs(" bytes)");
	}
}

// "1 file" / "3 files" onto the text being built.
static int bcount(ULONG v, const char *one, const char *many) {
	fm_bn((LONG)v);
	fm_bs(" ");
	return fm_bs(v == 1 ? one : many);
}

// The item's full entry from its provider: the pane's cache keeps only
// what the listing shows (no size on disk, no date for every view).
static void restat(const char *path, struct fm_entry *e) {
	const struct fm_provider_ops *p = fm_provider_for_path(path);
	struct fm_entry fresh;
	if (p && p->stat(path, &fresh) == 0)
		*e = fresh;
}

static void fmt_date(char *b, int max, const struct fm_entry *e) {
	static const char mon[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
	char m[4];
	int n;
	if (e->month < 1 || e->month > 12) {
		(fm_bat(b, max), fm_bs("-"));
		return;
	}
	memcpy(m, mon + (e->month - 1) * 3, 3);
	m[3] = 0;
	n = (fm_bat(b, max), fm_bn(e->day));
	n = fm_bs("-");
	n = fm_bs(m);
	n = fm_bs("-");
	if (e->year % 100 < 10)
		n = fm_bs("0");
	n = fm_bn(e->year % 100);
	n = fm_bs(" ");
	if (e->hour < 10)
		n = fm_bs("0");
	n = fm_bn(e->hour);
	n = fm_bs(":");
	if (e->minute < 10)
		n = fm_bs("0");
	fm_bn(e->minute);
}

// The drawer holding path ("DF0:a/b" -> "DF0:a", "DF0:b" -> "DF0:").
static void parent_of(const char *path, char *out) {
	int cut = (int)strlen(path);
	while (cut > 0 && path[cut - 1] != '/' && path[cut - 1] != ':')
		cut--;
	memcpy(out, path, (unsigned long)cut);
	if (cut > 0 && out[cut - 1] == '/')
		cut--;
	out[cut] = 0;
}

static ULONG be32(const UBYTE *p) {
	return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | p[3];
}

// File type from the name, the icon and the first bytes.
static void file_type(const char *path, const struct fm_entry *e, int native,
		      int icon, char *b, int max) {
	static UBYTE head[64];
	const struct fm_provider_ops *p = fm_provider_for_path(path);
	struct fm_file *f;
	LONG got = 0;
	int i, text;

	if (fm_provider_browsable(path)) { // e.g. "ZIP archive"
		static char loc[FM_MAX_PATH + 1];
		const struct fm_provider_ops *ap;
		int n = (int)strlen(path), k = 0;
		memcpy(loc, path, (unsigned long)n);
		loc[n] = '/';
		loc[n + 1] = 0;
		ap = fm_provider_for_path(loc);
		while (ap->name[k] && k < max - 10) {
			char c = ap->name[k];
			b[k++] = (char)(c >= 'a' && c <= 'z' ? c - 32 : c);
		}
		fm_bat_n(b, k, max);
		fm_bs(" archive");
		return;
	}
	if (ends_with_ci(path, ".info")) {
		(fm_bat(b, max), fm_bs("Workbench icon"));
		return;
	}
	if (e->size == 0) {
		(fm_bat(b, max), fm_bs("Empty file"));
		return;
	}
	if (p && (f = p->open(path, FM_OPEN_READ))) {
		got = p->read(f, head, sizeof(head));
		p->close(f);
	}
	if (got >= 4 && be32(head) == 0x000003F3UL) {
		(fm_bat(b, max), fm_bs(icon == FM_ASSOC_TOOL ? "Program (with an icon)"
							 : "Program"));
		return;
	}
	if (got >= 12 && be32(head) == 0x464F524DUL) { // "FORM"
		static const char *const kinds[][2] = {
			{ "ILBM", "IFF picture (ILBM)" }, { "8SVX", "IFF sound (8SVX)" },
			{ "FTXT", "IFF text (FTXT)" }, { "ANIM", "IFF animation (ANIM)" },
			{ "SMUS", "IFF music (SMUS)" } };
		for (i = 0; i < 5; i++)
			if (be32(head + 8) == be32((const UBYTE *)kinds[i][0])) {
				(fm_bat(b, max), fm_bs(kinds[i][1]));
				return;
			}
		(fm_bat(b, max), fm_bs("IFF file"));
		return;
	}
	if (got >= 4 && head[0] == 'P' && head[1] == 'K' && head[2] == 3
	    && head[3] == 4) {
		(fm_bat(b, max), fm_bs("ZIP archive"));
		return;
	}
	if (got >= 5 && head[2] == '-' && head[3] == 'l' && head[4] == 'h') {
		(fm_bat(b, max), fm_bs("LHA archive"));
		return;
	}
	for (text = got > 0, i = 0; i < got && text; i++)
		if (head[i] < 32 && head[i] != '\n' && head[i] != '\r'
		    && head[i] != '\t' && head[i] != 12 && head[i] != 0x1B)
			text = 0;
	if (text)
		(fm_bat(b, max), fm_bs((e->prot & FM_PROT_SCRIPT) ? "AmigaDOS script"
							   : "Text file"));
	else if (icon == FM_ASSOC_PROJECT)
		(fm_bat(b, max), fm_bs("Project (with an icon)"));
	else
		(fm_bat(b, max), fm_bs("Data file"));
	(void)native;
}

static void props_volume(const char *path) {
	static char name[FM_MAX_NAME], vname[12][FM_MAX_NAME], line[48];
	static char vdev[12][FM_MAX_DEV];
	const struct fm_provider_ops *p = fm_provider_for_path(path);
	ULONG free_kb = 0, total_kb = 0, used;
	int n = (int)strlen(path) - 1, i, nv, have;
	const char *dev = "";

	memcpy(name, path, (unsigned long)n); // "Work:" -> "Work"
	name[n] = 0;
	nv = fm_provider_roots(vname, vdev, 12);
	for (i = 0; i < nv; i++)
		if (fm_path_same(vname[i], name))
			dev = vdev[i];
	have = p && p->volinfo && p->volinfo(path, &free_kb, &total_kb) == 0;
	if (!fm_card_open(win, "Properties", 8))
		return;
	fm_card_line(0, "Name:", path);
	fm_card_line(1, "Type:", (dev[0] == 'D' && dev[1] == 'F') ? "Floppy disk"
			 : (fm_path_same(dev, "RAM") || fm_path_same(name, "RAM Disk"))
				? "RAM disk" : dev[0] ? "Hard disk" : "Volume");
	n = (fm_bat(line, sizeof(line)), fm_bs(dev[0] ? dev : "-"));
	if (dev[0])
		fm_bs(":");
	fm_card_line(2, "Device:", line);
	if (have && total_kb) {
		used = total_kb - free_kb;
		(fm_bat(line, sizeof(line)), fm_bkb(total_kb));
		fm_card_line(4, "Capacity:", line);
		n = (fm_bat(line, sizeof(line)), fm_bkb(used));
		n = fm_bs(" (");
		// used * 100 / total, without overflow on large drives
		n = fm_bn((LONG)(total_kb < 40000000UL ? used * 100 / total_kb
							    : used / (total_kb / 100)));
		fm_bs("%)");
		fm_card_line(5, "Used:", line);
		(fm_bat(line, sizeof(line)), fm_bkb(free_kb));
		fm_card_line(6, "Free:", line);
		fm_card_line(7, "", "");
		fm_card_bar(7, used * 1024, total_kb * 1024);
	} else {
		fm_card_line(4, "Space:", "unknown");
	}
	busy(0); // the card waits for the user
	fm_card_wait();
	fm_card_close();
}

static void props_file(const char *path, const struct fm_entry *e) {
	static char tool[FM_MAX_PATH], line[80], loc[FM_MAX_PATH];
	const struct fm_provider_ops *p = fm_provider_for_path(path);
	int native = p && (p->attributes & FM_ATTR_NATIVE);
	int arch = fm_provider_browsable(path);
	int icon = native ? fm_assoc_info(path, tool, sizeof(tool)) : FM_ASSOC_NONE;

	if (!fm_card_open(win, "Properties", 10))
		return;
	fm_card_line(0, "Name:", (const char *)e->name);
	file_type(path, e, native, icon, line, sizeof(line));
	fm_card_line(1, "Type:", line);
	if (arch)
		(fm_bat(line, sizeof(line)), fm_bs("File Manager (like a drawer)"));
	else if (!native)
		(fm_bat(line, sizeof(line)), fm_bs("- (copy it out first)"));
	else if (icon == FM_ASSOC_TOOL)
		(fm_bat(line, sizeof(line)), fm_bs("itself (a program)"));
	else if (icon == FM_ASSOC_PROJECT)
		(fm_bat(line, sizeof(line)), fm_bs(tool[0] ? tool : "- (no default tool)"));
	else if (icon == FM_ASSOC_NOLIB)
		(fm_bat(line, sizeof(line)), fm_bs("? (icon.library not available)"));
	else
		(fm_bat(line, sizeof(line)), fm_bs("- (no icon: asks when opened)"));
	fm_card_line(2, "Opens with:", line);
	parent_of(path, loc);
	fm_card_line(3, "Location:", loc);
	fmt_bytes(line, sizeof(line), e->size);
	fm_card_line(5, "Size:", line);
	if (e->disk_size)
		fmt_bytes(line, sizeof(line), e->disk_size);
	else
		(fm_bat(line, sizeof(line)), fm_bs("-"));
	fm_card_line(6, native ? "Size on disk:" : "Packed size:", line);
	fmt_date(line, sizeof(line), e);
	fm_card_line(8, "Modified:", line);
	fm_prot_string(e->prot, line);
	fm_card_line(9, "Protection:", line);
	busy(0); // the card waits for the user
	fm_card_wait();
	fm_card_close();
}

// Drawer (one) or a selection of several items: totals counted live.
static void props_many(const char *path, const struct fm_entry *e, int multi) {
	static char line[64], loc[FM_MAX_PATH], root[FM_MAX_PATH];
	struct fm_tally t;
	struct fm_entry se;
	ULONG idx = 0, sel_files = 0, sel_dirs = 0, last_files = (ULONG)-1;
	int walking = 0, started = 0, n;
	const struct fm_provider_ops *p = fm_provider_for_path(path);
	int native = p && (p->attributes & FM_ATTR_NATIVE);

	memset(&t, 0, sizeof(t));
	if (!multi)
		t.disk = e->disk_size; // the drawer's own header block
	if (!fm_card_open(win, "Properties", 10))
		return;
	if (multi) {
		n = (fm_bat(line, sizeof(line)), fm_bn((LONG)state.selected));
		fm_bs(" items");
		fm_card_line(0, "Selected:", line);
		fm_card_line(2, "Location:", cur_path);
	} else {
		fm_card_line(0, "Name:", (const char *)e->name);
		fm_card_line(1, "Type:", "Drawer");
		parent_of(path, loc);
		fm_card_line(2, "Location:", loc);
		fmt_date(line, sizeof(line), e);
		fm_card_line(8, "Modified:", line);
		fm_prot_string(e->prot, line);
		fm_card_line(9, "Protection:", line);
	}
	for (;;) {
		int more = 1;
		if (fm_card_poll())
			break; // closed while counting: stop
		if (!walking) { // the next drawer to count
			if (!multi) {
				if (started)
					more = 0;
				else
					memcpy(root, path, FM_MAX_PATH);
			} else if (!fm_pane_next_selected(&idx, &se)
				   || fm_pane_item_path(idx - 1, root)) {
				more = 0;
			} else if ((restat(root, &se), !se.is_dir)) {
				sel_files++;
				t.bytes += se.size;
				t.disk += se.disk_size;
				continue;
			} else {
				sel_dirs++;
				t.disk += se.disk_size;
			}
			started = 1;
			if (!more)
				break;
			walking = fm_tally_begin(root) == 0;
			if (!walking)
				t.partial = 1;
		}
		if (walking && !fm_tally_step(&t)) {
			fm_tally_end();
			walking = 0;
		}
		if (t.files + t.dirs + sel_files != last_files) { // live counts
			last_files = t.files + t.dirs + sel_files;
			if (multi) {
				n = (fm_bat(line, sizeof(line)), bcount(sel_files, "file", "files"));
				n = fm_bs(", ");
				bcount(sel_dirs, "drawer", "drawers");
				fm_card_line(1, "Type:", line);
			}
			fmt_bytes(line, sizeof(line), t.bytes);
			fm_card_line(4, "Size:", line);
			fmt_bytes(line, sizeof(line), t.disk);
			fm_card_line(5, native ? "Size on disk:" : "Packed size:",
				     line);
			n = (fm_bat(line, sizeof(line)), bcount(t.files, "file", "files"));
			n = fm_bs(", ");
			n = bcount(t.dirs, "drawer", "drawers");
			fm_bs(" ...");
			fm_card_line(6, multi ? "Inside:" : "Contains:", line);
		}
	}
	fm_tally_end();
	if (!fm_card_poll()) { // finished: final counts, no "..."
		n = (fm_bat(line, sizeof(line)), bcount(t.files, "file", "files"));
		n = fm_bs(", ");
		n = bcount(t.dirs, "drawer", "drawers");
		if (t.partial)
			fm_bs(" (some unread)");
		fm_card_line(6, multi ? "Inside:" : "Contains:", line);
		busy(0); // the card waits for the user
	fm_card_wait();
	}
	fm_card_close();
}

// 512 -> "512K", 7680 -> "7.5M", 131072 -> "128M", 0 -> "none".
static int bkb(ULONG kb) {
	if (!kb)
		return fm_bs("none");
	return fm_bkb(kb);
}

// Kickstart name from exec's version.
static const char *kick_name(UWORD v) {
	switch (v) {
	case 33: return "1.2";
	case 34: return "1.3";
	case 36: return "2.0";
	case 37: return "2.04";
	case 39: return "3.0";
	case 40: return "3.1";
	case 44: return "3.5";
	case 45: return "3.9";
	case 46: return "3.1.4";
	case 47: return "3.2";
	default: return 0;
	}
}

// The computer root: what machine this is.
static void props_computer(void) {
	static struct fm_hwinfo h;
	static char line[48];
	const char *k;
	int n;

	fm_hw_probe(&h); // microseconds: no clock measurement
	if (!fm_card_open(win, "Properties", 11))
		return;
	fm_card_line(0, "Name:", fm_prefs_computer_name());
	n = (fm_bat(line, sizeof(line)), fm_bs(h.chipset));
	fm_bs(h.ntsc ? " (NTSC)" : " (PAL)");
	fm_card_line(1, "Chipset:", line);
	k = kick_name(h.kick_ver);
	fm_bat(line, sizeof(line));
	if (k)
		fm_bs(k);
	n = fm_bs(k ? " (exec " : "exec ");
	n = fm_bn((LONG)h.kick_ver);
	n = fm_bs(".");
	n = fm_bn((LONG)h.kick_rev);
	if (k)
		fm_bs(")");
	fm_card_line(2, "Kickstart:", line);

	n = (fm_bat(line, sizeof(line)), fm_bs(h.cpu_ec ? "68EC/LC" : ""));
	n = fm_bn(h.cpu_ec ? 60 : (LONG)h.cpu);
	fm_card_line(4, "CPU:", line);
	if (!h.fpu) {
		(fm_bat(line, sizeof(line)), fm_bs("none"));
	} else if (h.fpu == 68040 || h.fpu == 68060) { // on the CPU chip
		n = (fm_bat(line, sizeof(line)), fm_bn((LONG)h.fpu));
		n = fm_bs(" built-in");
	} else {
		(fm_bat(line, sizeof(line)), fm_bn((LONG)h.fpu)); // a separate chip
	}
	fm_card_line(5, "FPU:", line);
	fm_card_line(6, "MMU:", h.mmu == FM_HW_MMU_ON ? "in use"
			      : h.mmu == FM_HW_MMU_OFF ? "not in use" : "none");

	(fm_bat(line, sizeof(line)), bkb(h.chip_kb));
	fm_card_line(8, "Chip RAM:", line);
	(fm_bat(line, sizeof(line)), bkb(h.slow_kb));
	fm_card_line(9, "Slow RAM:", line);
	(fm_bat(line, sizeof(line)), bkb(h.fast_kb));
	fm_card_line(10, "Fast RAM:", line);
	busy(0); // the card waits for the user
	fm_card_wait();
	fm_card_close();
}

// For the AmigaDOS Version command ("Version FileManager"). The About
// card shows its text, which also keeps the linker from dropping it.
static const char fm_ver[] = "$VER: FileManager " FM_VERSION " (" FM_DATE ")";
#define FM_VER_TEXT (fm_ver + 18) // "1.0 (22.12.2026)"

// Help > About: name, version and build.
static void cmd_about(void) {
	if (!fm_card_open(win, "About " FM_NAME, 5))
		return;
	fm_card_line(0, "", FM_NAME);
	fm_card_line(1, "Version:", FM_VER_TEXT);
	fm_card_line(2, "Build:", FM_BUILD);
	fm_card_line(4, "Runs on:", "Kickstart 1.3 or later, 512K");
	busy(0); // the card waits for the user
	fm_card_wait();
	fm_card_close();
}

// Help > Keys (and the Help key): the keyboard at a glance.
static void cmd_keys(void) {
	static const char *const keys[][2] = {
		{ "Tab", "Tree <-> file pane" },
		{ "Cursor keys", "Move (Shift: a page at a time)" },
		{ "Ctrl+cursor", "Move without selecting" },
		{ "Space", "Select / deselect" },
		{ "Return", "Open (tree: open/close)" },
		{ "Del", "Delete" },
		{ "Esc", "Cancel; stop a search" },
		{ "Help", "This list" },
		{ "Backspace", "Up a level" },
		{ "R-Amiga+B / W", "Back / Forward" },
		{ "R-Amiga+L", "Type a location (toolbar)" },
		{ "R-Amiga+key", "Menu shortcuts (see menus)" },
		{ "Right button", "Context menu" },
	};
	int i, n = (int)(sizeof(keys) / sizeof(keys[0]));
	if (!fm_card_open(win, "Keys", n))
		return;
	for (i = 0; i < n; i++)
		fm_card_line(i, keys[i][0], keys[i][1]);
	busy(0); // the card waits for the user
	fm_card_wait();
	fm_card_close();
}

static void cmd_props(void) {
	busy(1); // reading what the card shows (off at its fm_card_wait)
	static char path[FM_MAX_PATH];
	struct fm_entry e;
	ULONG idx = 0;
	int l;

	fm_find_stop(); // the count needs directory handles
	memset(&e, 0, sizeof(e));
	if (state.selected > 1) {
		props_many(cur_path, &e, 1);
	} else if (state.selected == 1) {
		if (!fm_pane_next_selected(&idx, &e)
		    || fm_pane_item_path(idx - 1, path))
			return;
		l = (int)strlen(path);
		if (l > 0 && path[l - 1] == ':') {
			props_volume(path); // a volume in the Computer view
			goto done;
		}
		restat(path, &e);
		if (e.is_dir)
			props_many(path, &e, 0);
		else
			props_file(path, &e);
	} else if (!cur_path[0]) { // nothing selected at the root: the computer
		props_computer();
	} else { // nothing selected: the shown location
		const struct fm_provider_ops *p;
		memcpy(path, cur_path, FM_MAX_PATH);
		l = (int)strlen(path);
		if (path[l - 1] == ':') {
			props_volume(path);
		} else {
			if (path[l - 1] == '/') // inside an archive: the archive
				path[l - 1] = 0;
			p = fm_provider_for_path(path);
			if (!p || p->stat(path, &e))
				return;
			if (e.is_dir)
				props_many(path, &e, 0);
			else
				props_file(path, &e);
		}
	}
done:
	draw_status();
}

// Right button over the tree: Rename (the computer root only) and Properties
// for the node under the pointer. Like Explorer, this does not navigate: the
// commands act on that node, not on the pane's selection.
static int tree_cmd; // dispatching a tree-menu command (tsrc/tdir set)

static int tree_menu(WORD mx, WORD my) {
	static UBYTE tc[20];
	static const char *labels[20];
	static char path[FM_MAX_PATH];
	UBYTE enabled[20];
	struct fm_entry e;
	const struct fm_provider_ops *p;
	UWORD node = fm_tree_node_at(mx, my);
	int i, n = 0, pick, l, kind, native, quit = 0;

	if (node == FM_TREE_NO_NODE)
		return 0;
	fm_tree_node_path(node, path);
	l = (int)strlen(path);
	// 0 the computer, 1 a volume, 2 a drawer, 3 an archive ("X.zip/")
	kind = !l ? 0 : path[l - 1] == ':' ? 1 : path[l - 1] == '/' ? 3 : 2;
	p = l ? fm_provider_for_path(path) : 0;
	native = p && (p->attributes & FM_ATTR_NATIVE);
#define ADD(c) (tc[n++] = (UBYTE)(c))
	if (kind == 0) {
		ADD(FM_CMD_RENAME);
		ADD(FM_CMD_NONE);
	} else {
		ADD(FM_CMD_OPEN);
		ADD(FM_CMD_NONE);
		if (kind >= 2) {
			ADD(FM_CMD_CUT);
			ADD(FM_CMD_CLIPCOPY);
		}
		ADD(FM_CMD_PASTE);
		ADD(FM_CMD_NONE);
		if (kind >= 2) {
			ADD(FM_CMD_COPY);
			ADD(FM_CMD_MOVE);
			ADD(FM_CMD_NONE);
			ADD(FM_CMD_RENAME);
			ADD(FM_CMD_DELETE);
		}
		if (kind != 3)
			ADD(FM_CMD_NEWDIR);
		if (tc[n - 1] != FM_CMD_NONE)
			ADD(FM_CMD_NONE);
		if (native && kind != 3) {
			ADD(FM_CMD_CLI_HERE);
			ADD(FM_CMD_NONE);
		}
	}
	ADD(FM_CMD_PROPS);
#undef ADD
	for (i = 0; i < n; i++) {
		labels[i] = tc[i] == FM_CMD_NONE ? 0 : cmd_label(tc[i]);
		enabled[i] = (UBYTE)(tc[i] != FM_CMD_NONE);
	}
	modal(1);
	pick = fm_popup(win, (WORD)(win->LeftEdge + mx), (WORD)(win->TopEdge + my),
			labels, enabled, n);
	modal(0);
	if (pick < 0 || tc[pick] == FM_CMD_NONE) {
		draw_status();
		return 0;
	}
	if (kind == 0 && tc[pick] == FM_CMD_RENAME) {
		rename_computer();
		draw_status();
		return 0;
	}
	switch (tc[pick]) {
	case FM_CMD_OPEN: // show it in the pane, as a click would
		if (fm_tree_select_path(path)) {
			fm_tree_draw();
			navigate();
		}
		return 0;
	case FM_CMD_PROPS:
		fm_find_stop(); // the count needs directory handles
		memset(&e, 0, sizeof(e));
		if (!l) {
			props_computer();
		} else if (kind == 1) {
			props_volume(path);
		} else {
			if (kind == 3) // an archive node: the archive file
				path[l - 1] = 0;
			if (p && !p->stat(path, &e)) {
				if (e.is_dir)
					props_many(path, &e, 0);
				else
					props_file(path, &e);
			}
		}
		draw_status();
		return 0;
	}
	// Everything else runs the ordinary command on this node.
	memcpy(tdir, path, FM_MAX_PATH);
	tsrc[0] = 0;
	if (kind >= 2) {
		memcpy(tsrc, path, FM_MAX_PATH);
		if (kind == 3)
			tsrc[l - 1] = 0; // the archive file itself
	}
	tree_cmd = 1;
	quit = dispatch(tc[pick]);
	tree_cmd = 0;
	tsrc[0] = tdir[0] = 0;
	return quit;
}

// ---- CLI Here --------------------------------------------------------------------
// Opens a new CLI in the selected drawer (exactly one drawer selected) or
// else in the directory being shown.

static void cmd_cli_here(void) {
	static char dir[FM_MAX_PATH];
	struct fm_entry e;
	ULONG idx = 0;
	int err, n;

	if (tdir[0])
		memcpy(dir, tdir, FM_MAX_PATH); // the tree node
	else if (fm_pane_selected_count() == 1 && fm_pane_next_selected(&idx, &e)
		&& e.is_dir && fm_pane_item_path(idx - 1, dir) == 0)
		; // the selected drawer
	else
		memcpy(dir, cur_path, FM_MAX_PATH);
	err = fm_shell_cli_here(dir);
	n = (fm_bat(op_msg, sizeof(op_msg)), fm_bs(err ? "CLI Here: " : "CLI opened in "));
	if (err) {
		n = fm_bs(fm_shell_why());
		if (fm_shell_last_ioerr()) { // AmigaDOS's own reason
			n = fm_bs(" (dos ");
			n = fm_bn(fm_shell_last_ioerr());
			fm_bs(")");
		}
	} else
		fm_bs(dir);
}

// ---- find files (task 5.2) --------------------------------------------------------
// Matches stream into the pane (results mode) while the event loop calls
// fm_find_step between input events; Esc or navigating away stops it.

static void cmd_find(void) {
	static char pattern[FM_MAX_NAME] = "*";
	int recurse, err, n;

	if (!fm_ask_string(win, "Find Files", "Name pattern (* and ?):", pattern,
			   FM_MAX_NAME))
		return;
	recurse = fm_confirm(win, "Search the drawers inside it too?", 0,
			     "Yes", "No");
	fm_pane_results_begin(cur_path);
	state.selected = 0;
	err = fm_find_start(cur_path, pattern, recurse);
	if (err) {
		n = (fm_bat(op_msg, sizeof(op_msg)), fm_bs("Find: "));
		fm_bs(fm_err_text(err));
	} else
		(fm_bat(op_msg, sizeof(op_msg)), fm_bs("Searching... Esc stops"));
}

// Called from the event loop after a search step finished the walk.
static void find_finished(int stopped) {
	int n = (fm_bat(op_msg, sizeof(op_msg)), fm_bs(stopped ? "Search stopped: " : "Search done: "));
	n = fm_bn((LONG)fm_find_found());
	fm_bs(" found");
	draw_status();
}

// ---- sorting (task 5.1) -----------------------------------------------------------

static void apply_sort_state(void) {
	fm_pane_set_sort(state.sort == FM_CMD_SORT_NONE
				 ? FM_SORT_NONE : state.sort - FM_CMD_SORT_NAME,
			 state.sort_rev, state.dirs_first);
}

// Clicking a detail-view column header: the same column again flips the
// direction, another column sorts by it ascending.
static void header_click(int key) {
	UBYTE cmd = (UBYTE)(FM_CMD_SORT_NAME + key);
	if (cmd == state.sort)
		state.sort_rev = (UBYTE)!state.sort_rev;
	else {
		state.sort = cmd;
		state.sort_rev = 0;
	}
	apply_sort_state();
	remember_view();
	sync_menus();
	draw_status();
}

// ---- dispatch -----------------------------------------------------------------

// Returns 1 when the program should quit.
static int dispatch_cmd(int cmd);

static int dispatch(int cmd) {
	int r;
	modal(1); // no MENUVERIFY while the command (and its dialogs) runs
	r = dispatch_cmd(cmd);
	modal(0);
	return r;
}

static int dispatch_cmd(int cmd) {
	// (A tree-menu command acts on its node, not on the pane selection
	// the enabled state is about.)
	if (!tree_cmd && !fm_cmd_enabled(cmd, &state))
		return 0;
	last_cmd = cmd_label(cmd);
	// A running search holds directory handles: file operations stop it
	// (view, sort and selection changes may run alongside).
	if (fm_find_active() && cmd != FM_CMD_SELALL && cmd != FM_CMD_SELNONE
		&& !(cmd >= FM_CMD_VIEW_ICONS && cmd <= FM_CMD_DIRS_FIRST)) {
		fm_find_stop();
		find_finished(1);
	}
	switch (cmd) {
	case FM_CMD_QUIT:
		return 1;
	case FM_CMD_SELALL:
		fm_pane_select_all();
		state.selected = (UWORD)fm_pane_selected_count();
		break;
	case FM_CMD_SELNONE:
		fm_pane_select_none();
		state.selected = 0;
		break;
	case FM_CMD_VIEW_ICONS:
	case FM_CMD_VIEW_LIST:
	case FM_CMD_VIEW_DETAILS:
	case FM_CMD_VIEW_LARGE:
		state.view = (UBYTE)cmd;
		fm_pane_set_view(cmd == FM_CMD_VIEW_ICONS ? FM_VIEW_ICONS
				 : cmd == FM_CMD_VIEW_LIST ? FM_VIEW_LIST
				 : cmd == FM_CMD_VIEW_DETAILS ? FM_VIEW_DETAILS
				 : FM_VIEW_LARGE);
		remember_view();
		break;
	case FM_CMD_CUT:
		cmd_clip_put(FM_CLIP_CUT);
		break;
	case FM_CMD_CLIPCOPY:
		cmd_clip_put(FM_CLIP_COPY);
		break;
	case FM_CMD_PASTE:
		cmd_paste();
		break;
	case FM_CMD_COPY:
	case FM_CMD_MOVE:
		cmd_copy_to(cmd == FM_CMD_MOVE);
		break;
	case FM_CMD_RENAME:
		cmd_rename();
		break;
	case FM_CMD_DELETE:
		run_delete();
		break;
	case FM_CMD_NEWDIR:
		cmd_newdir();
		break;
	case FM_CMD_ATTRS:
		cmd_attrs();
		break;
	case FM_CMD_PACK:
	case FM_CMD_PACK2:
	case FM_CMD_PACK3:
		cmd_pack(cmd - FM_CMD_PACK);
		break;
	case FM_CMD_TEST:
		cmd_test();
		break;
	case FM_CMD_PROPS:
		cmd_props();
		break;
	case FM_CMD_ABOUT:
		cmd_about();
		break;
	case FM_CMD_KEYS:
		cmd_keys();
		break;
	case FM_CMD_SORT_NONE:
	case FM_CMD_SORT_NAME:
	case FM_CMD_SORT_SIZE:
	case FM_CMD_SORT_DATE:
	case FM_CMD_SORT_TYPE:
		state.sort = (UBYTE)cmd;
		apply_sort_state();
		remember_view();
		break;
	case FM_CMD_SORT_REV:
		state.sort_rev = (UBYTE)!state.sort_rev;
		apply_sort_state();
		remember_view();
		break;
	case FM_CMD_DIRS_FIRST:
		state.dirs_first = (UBYTE)!state.dirs_first;
		apply_sort_state();
		remember_view();
		break;
	case FM_CMD_FIND:
		cmd_find();
		break;
	case FM_CMD_OPEN:
		cmd_open();
		break;
	case FM_CMD_CLI_HERE:
		cmd_cli_here();
		break;
	case FM_CMD_REFRESH:
		fm_tree_refresh();
		fm_tree_draw();
		navigate();
		break;
	case FM_CMD_BACK:
		go_history(-1);
		break;
	case FM_CMD_FORWARD:
		go_history(1);
		break;
	case FM_CMD_UP:
		op_msg[0] = 0;
		if (fm_tree_select_parent()) {
			fm_tree_draw();
			navigate();
		}
		break;
	case FM_CMD_TOOLBAR: // File > Options > Address Toolbar
		toolbar_on = !toolbar_on;
		fm_prefs_set_toolbar(toolbar_on);
		tb_field_active = 0;
		clear_interior();
		layout();
		draw_all();
		break;
	case FM_CMD_OPTIONS: // only opens its submenu
		break;
	default:
		// Other commands are wired up by tasks 5.x.
		break;
	}
	sync_menus();
	draw_status();
	return 0;
}

static int handle_menupick(UWORD code) {
	while (code != MENUNULL) {
		struct MenuItem *it = ItemAddress(strip, code);
		int i;
		if (!it)
			break;
		for (i = 0; i < NCMDS; i++)
			if (itemp[i] == it && cmds[i].cmd != FM_CMD_NONE
			    && dispatch(cmds[i].cmd))
				return 1;
		code = it->NextSelect;
	}
	return 0;
}

static int handle_rawkey(UWORD code, UWORD qual) {
	if (dragging) { // Shift/Ctrl pressed or released: copy or move?
		UWORD k = (UWORD)(code & ~RAWKEY_UP), bit;
		bit = k == 0x60   ? IEQUALIFIER_LSHIFT
		      : k == 0x61 ? IEQUALIFIER_RSHIFT
		      : k == 0x63 ? IEQUALIFIER_CONTROL
				  : 0;
		if (bit) {
			// the event's qualifier may not include its own key yet
			qual = (UWORD)(code & RAWKEY_UP ? qual & ~bit : qual | bit);
			if (drag_moved)
				drag_feedback(qual);
			return 0;
		}
	}
	if (code & RAWKEY_UP)
		return 0;
	if (!dragging && code == 0x41) // Backspace: up a level
		return fm_cmd_enabled(FM_CMD_UP, &state) ? dispatch(FM_CMD_UP) : 0;
	if (!dragging && code == 0x28 && (qual & IEQUALIFIER_RCOMMAND)) {
		if (tb_added) { // Right-Amiga+L: type a location
			tb_si.BufferPos = tb_si.NumChars; // to append or edit
			ActivateGadget(&tb_g, win, 0);
			tb_field_active = 1;
		}
		return 0;
	}
	if (dragging) { // Esc (or any key) cancels a drag in progress
		if (code == RAWKEY_ESC) {
			drag_end_visual();
			draw_status();
		}
		return 0;
	}
	if (fm_find_active() && code == RAWKEY_ESC) { // stop the search
		fm_find_stop();
		find_finished(1);
		return 0;
	}
	if (code == RAWKEY_TAB) { // move keyboard focus tree <-> pane
		pane_focus = !pane_focus;
		fm_pane_set_focus(pane_focus);
		draw_status();
		return 0;
	}
	if (pane_focus && code == RAWKEY_RETURN) { // opens, like a double-click
		// Nothing selected: take the item under the cursor (as Space would).
		if (state.selected == 0 && fm_pane_key(RAWKEY_SPACE, 0))
			selection_changed();
		return dispatch(FM_CMD_OPEN);
	}
	if (pane_focus) {
		if (fm_pane_key(code, qual))
			selection_changed();
	} else if ((busy(1), fm_tree_key(code))) { // keys drive the tree
		fm_tree_draw();
		navigate();
		return 0;
	}
	if (code == RAWKEY_DEL)
		return dispatch(FM_CMD_DELETE);
	if (code == RAWKEY_HELP)
		return dispatch(FM_CMD_KEYS);
	return 0;
}

int fm_ui_run(void) {
	struct Screen wb;
	struct ExtNewWindow nw; // NewWindow + tags (used on 3.0+ only)
	static struct TagItem wtags[2];
	int quit = 0, i;

	// Size the window to the Workbench screen (PAL/NTSC, hires/lores).
	memset(&wb, 0, sizeof(wb));
	if (!GetScreenData((APTR)&wb, sizeof(wb), WBENCHSCREEN, 0)) {
		wb.Width = 640;
		wb.Height = 200;
	}

	GfxBase = (struct GfxBase *)OpenLibrary((CONST_STRPTR)"graphics.library", 0);
	if (!GfxBase)
		return 1;
	if (GfxBase->DefaultFont) {
		font_w = (WORD)GfxBase->DefaultFont->tf_XSize;
		item_h = (WORD)(GfxBase->DefaultFont->tf_YSize + 2);
	}
	{
		// Laced and high-resolution screens (over 300 lines: PAL/NTSC
		// interlace, productivity, RTG) have about square pixels, so
		// text rows look squashed and tree nodes are small targets
		// for the mouse. Give tree rows 3/4 of the font height extra,
		// at most 8 pixels, so a 1080p screen does not spread them
		// far apart.
		WORD extra = (WORD)((item_h - 2) * 3 / 4);
		if (extra > 8)
			extra = 8;
		tree_row_h = (WORD)(wb.Height > 300 ? item_h + extra : item_h);
	}
	pack_setup(); // the create commands, from the archive providers
	if (!fm_sys_info()->enhanced) // Large Icons: expanded 2.0+ systems only
		for (i = 0; i < NCMDS; i++)
			if (cmds[i].cmd == FM_CMD_VIEW_LARGE)
				cmds[i].menu = FM_MENU_COUNT;
	build_menus();
	if (!fm_tree_init() || !fm_pane_init() || !fm_ops_init()) {
		CloseLibrary((struct Library *)GfxBase);
		return 1;
	}

	memset(&nw, 0, sizeof(nw));
	nw.LeftEdge = 0;
	nw.TopEdge = 11; // below the screen title bar
	nw.Width = wb.Width;
	nw.Height = (WORD)(wb.Height - 11);
	nw.DetailPen = (UBYTE)-1; // screen defaults
	nw.BlockPen = (UBYTE)-1;
	nw.IDCMPFlags = IDCMP_CLOSEWINDOW | IDCMP_MENUPICK | IDCMP_RAWKEY
			| IDCMP_NEWSIZE | IDCMP_REFRESHWINDOW
			| IDCMP_MOUSEBUTTONS | IDCMP_GADGETDOWN
			| IDCMP_GADGETUP | IDCMP_MOUSEMOVE
			| IDCMP_MENUVERIFY | IDCMP_DISKINSERTED
			| IDCMP_DISKREMOVED | IDCMP_ACTIVEWINDOW;
	nw.Flags = WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET
		   | WFLG_SIZEGADGET | WFLG_ACTIVATE | WFLG_SMART_REFRESH;
	// SMART_REFRESH: Intuition keeps what a dialog, card or another
	// program's window covers and puts it back itself. With SIMPLE_REFRESH
	// a card dragged around while its own loop ran (our event loop not
	// there to answer IDCMP_REFRESHWINDOW) wiped the window beneath (seen
	// on real hardware). Costs chip RAM only for the parts covered.
	nw.Title = (UBYTE *)"File Manager";
	nw.Type = WBENCHSCREEN;
	nw.MinWidth = 200;
	nw.MinHeight = 60;
	nw.MaxWidth = (UWORD)-1;
	nw.MaxHeight = (UWORD)-1;

	if (IntuitionBase->LibNode.lib_Version >= 39) {
		// 3.0+: "New Look" menus. Never on 1.3, which has no tags.
		wtags[0].ti_Tag = WA_NewLookMenus;
		wtags[0].ti_Data = TRUE;
		wtags[1].ti_Tag = TAG_DONE;
		nw.Flags |= WFLG_NW_EXTENDED;
		nw.Extension = wtags;
	}
	win = OpenWindow((struct NewWindow *)&nw);
	idcmp_base = nw.IDCMPFlags;
	if (!win) {
		CloseLibrary((struct Library *)GfxBase);
		return 1;
	}

	state.selected = 0;
	state.view = FM_CMD_VIEW_ICONS;
	// Disk order until the user asks for sorting (header or View menu);
	// "Drawers First" then groups drawers when a sort is chosen.
	state.sort = FM_CMD_SORT_NONE;
	state.dirs_first = 1;
	fm_pane_set_sort(FM_SORT_NONE, 0, 1);
	gt_menus(win->WScreen); // 2.0+; else the classic strip stays
	for (i = 0; i < NCMDS; i++)
		enabled_now[i] = 1; // both strips start everything enabled
	SetMenuStrip(win, strip);
	{ // public port for drops; a second window says which it is
		static char title[20] = "File Manager ";
		int num = fm_ipc_open(win);
		fm_wb_open(win); // Workbench icons can be dropped here (2.0+)
		fm_volwatch_open(); // disk changes: follow-up volume checks
		fm_notify_open();   // other programs' changes (2.0+)
		if (num > 1) {
			title[13] = (char)('0' + num);
			title[14] = 0;
			SetWindowTitles(win, (UBYTE *)title, (UBYTE *)~0);
		}
	}
	fm_hist_init();             // Back/Forward (scratch pool)
	toolbar_on = fm_prefs_toolbar();
	tb_setup();
	for (i = 0; i < TB_BUTTONS; i++)
		tb_drawn[i] = 2;
	layout();
	navigate(); // starts at the computer root
	draw_all();

	while (!quit) {
		struct IntuiMessage *msg;
		fm_sys_sample(); // task 7.3: chip low-water mark
		// While a listing streams in, poll for input between batches of
		// entries instead of sleeping, so the window stays usable.
		// Sleep until the window or another File Manager (a drop)
		// has something - unless window messages are already queued.
		if (!fm_pane_loading() && !fm_find_active()
		    && !fm_pane_icons_pending()
		    && win->UserPort->mp_MsgList.lh_TailPred
		       == (struct Node *)&win->UserPort->mp_MsgList)
			Wait((1UL << win->UserPort->mp_SigBit) | fm_ipc_sigmask()
			     | fm_wb_sigmask() | fm_volwatch_sigmask()
			     | fm_notify_sigmask());
		if (fm_volwatch_due() || (vol_pending && !dragging && !banding
					  && !splitting))
			volume_check();
		if (fm_notify_due())
			refresh_pending = 1;
		if (refresh_pending && !dragging && !banding && !splitting
		    && !fm_pane_loading())
			auto_refresh();
		while (!quit && (msg = (struct IntuiMessage *)GetMsg(win->UserPort))) {
			ULONG cls = msg->Class;
			UWORD code = msg->Code, qual = msg->Qualifier;
			WORD mx = msg->MouseX, my = msg->MouseY;
			ULONG secs = msg->Seconds, mics = msg->Micros;
			APTR addr = msg->IAddress;
			int ctx = 0;
			// Right button over the pane or a tree node: cancel the menu
			// bar (it is shown only after this message is replied to)
			// and open a context menu instead. Elsewhere menus work as
			// usual. A Right-Amiga menu shortcut sends MENUVERIFY too
			// (seen on KS3.2): with the pointer over the pane it opened
			// the context menu and the cancel swallowed the shortcut.
			// Only a press of the menu button counts.
			if (cls == IDCMP_MENUVERIFY && code == MENUHOT
			    && ((qual & IEQUALIFIER_RBUTTON)
				|| !(qual & IEQUALIFIER_RCOMMAND))) {
				if (fm_pane_in_area(mx, my))
					ctx = 1;
				else if (fm_tree_node_at(mx, my) != FM_TREE_NO_NODE)
					ctx = 2; // a tree node: its own small menu
				if (ctx)
					msg->Code = MENUCANCEL;
			}
			ReplyMsg((struct Message *)msg);
			if (ctx) {
				quit = ctx == 1 ? context_menu(mx, my) : tree_menu(mx, my);
				continue;
			}
			if (cls == IDCMP_DISKINSERTED || cls == IDCMP_DISKREMOVED) {
				volume_check();
				fm_volwatch_event();
				continue;
			}
			if (cls == IDCMP_ACTIVEWINDOW) {
				// Back from elsewhere: something may have been
				// mounted meanwhile (cheap: no disk is read).
				volume_check();
				continue;
			}
			switch (cls) {
			case IDCMP_CLOSEWINDOW:
				quit = 1;
				break;
			case IDCMP_MENUPICK:
				quit = handle_menupick(code);
				break;
			case IDCMP_RAWKEY:
				quit = handle_rawkey(code, qual);
				break;
			case IDCMP_MOUSEBUTTONS:
				// Drag & drop (task 4.5): the pane marks the
				// source on press; release runs the copy or hands
				// over to the destination chooser. (SELECTDOWN of
				// the left button only - the right button keeps its
				// context-menu behaviour.)
				// Only Ctrl/Shift (multi-select clicks) rule out a
				// drag; mouse events always carry other qualifier
				// bits (and the keyboard mouse adds Amiga + Alt).
				if (splitting && code == SELECTUP) {
					split_end();
					break;
				}
				if (code == SELECTDOWN)
					tb_field_active = 0; // a click ends typing
				if (tb_pressed >= 0 && code == SELECTUP) {
					int k = tb_pressed;
					tb_pressed = -1;
					tb_draw_button(k); // up again
					if (tb_button_at(mx, my) == k)
						quit = dispatch(tb_cmd[k]);
					break;
				}
				if (code == SELECTDOWN && tb_button_at(mx, my) >= 0) {
					int k = tb_button_at(mx, my);
					if (fm_cmd_enabled(tb_cmd[k], &state)) {
						tb_pressed = k;
						tb_draw_button(k); // held down
					}
					break;
				}
				if (code == SELECTDOWN && on_divider(mx, my)) {
					split_begin();
					break;
				}
				if (code == SELECTDOWN) {
					int key = fm_pane_header_hit(mx, my);
					static ULONG last_s, last_m;
					static LONG last_item = -1;
					LONG it;
					if (key >= 0) { // a column header: sort by it
						header_click(key);
						break;
					}
					// Double-click on an item opens it (Intuition's
					// DoubleClick() honours the Preferences setting).
					it = mx >= pane_x ? fm_pane_item_at(mx, my) : -1;
					if (it >= 0 && it == last_item
						&& DoubleClick(last_s, last_m, secs, mics)) {
						last_item = -1;
						fm_pane_click(mx, my, 0); // just this one
						selection_changed();
						quit = dispatch(FM_CMD_OPEN);
						break;
					}
					last_item = it;
					last_s = secs;
					last_m = mics;
				}
				if (code == SELECTDOWN
					&& !(qual & (IEQUALIFIER_CONTROL
						     | IEQUALIFIER_LSHIFT
						     | IEQUALIFIER_RSHIFT))
					&& mx >= pane_x) {
					LONG it = fm_pane_item_at(mx, my);
					if (it >= 0 && !fm_pane_is_selected((ULONG)it)) {
						// Pressing an unselected item selects
						// it first, so it can be dragged at once.
						if (!pane_focus) {
							pane_focus = 1;
							fm_pane_set_focus(1);
						}
						fm_pane_click(mx, my, 0);
						selection_changed();
					}
					if (fm_pane_drag_start(mx, my)) {
						dragging = 1;
						drag_moved = 0;
						drag_begin();
						// Intuition sends MOUSEMOVE only when asked.
						ReportMouse(TRUE, win);
						break;
					}
				}
				if (banding && code == SELECTUP) {
					fm_pane_band_end();
					banding = 0;
					ReportMouse(FALSE, win);
					ModifyIDCMP(win, idcmp_base);
					selection_changed();
					break;
				}
				if (dragging && code == SELECTUP) {
					// Released on the item it started from (or not
					// moved at all): a click, which selects just that
					// item (Explorer-like for multi-selections).
					if (!drag_moved && mx >= pane_x
						&& fm_pane_item_at(mx, my)
						   == fm_pane_drag_origin()) {
						drag_end_visual();
						fm_pane_click(mx, my, 0);
						selection_changed();
						break;
					}
					drag_drop(mx, my, qual);
					break;
				}
				if (code != SELECTDOWN)
					break;
				if (mx >= pane_x) { // a click gives the pane focus
					if (!pane_focus) {
						pane_focus = 1;
						fm_pane_set_focus(1);
					}
					// Empty space: a rubber band (a plain click
					// there just ends up clearing the selection).
					if (fm_pane_item_at(mx, my) < 0
					    && fm_pane_band_start(mx, my, qual)) {
						banding = 1;
						ReportMouse(TRUE, win);
						// ticks scroll the band
						ModifyIDCMP(win, idcmp_base
							    | IDCMP_INTUITICKS);
						selection_changed();
						break;
					}
					fm_pane_click(mx, my, qual);
					selection_changed();
				} else {
					if (pane_focus) {
						pane_focus = 0;
						fm_pane_set_focus(0);
						draw_status();
					}
					busy(1); // expanding may read a disk
					if (fm_tree_click(mx, my)) {
						fm_tree_draw();
						navigate();
					}
				}
				break;
			case IDCMP_GADGETDOWN:
			case IDCMP_GADGETUP:
			case IDCMP_MOUSEMOVE:
				if (addr == (APTR)&tb_g && cls == IDCMP_GADGETDOWN) {
					tb_field_active = 1;
					break;
				}
				if (addr == (APTR)&tb_g && cls == IDCMP_GADGETUP) {
					int esc = code == FM_ESC_CODE, k;
					tb_field_active = 0;
					for (k = 0; tb_buf[k]; k++)
						if (tb_buf[k] == FM_ESC_CODE)
							esc = 1; // 1.3: Esc typed in
					if (esc)
						tb_set_field(); // back to the location
					else
						go_typed((const char *)tb_buf);
					break;
				}
				if (banding && cls == IDCMP_MOUSEMOVE) {
					if (fm_pane_band_move(mx, my))
						draw_status(); // running count
				} else if (splitting && cls == IDCMP_MOUSEMOVE)
					split_move(mx);
				else if (dragging && cls == IDCMP_MOUSEMOVE)
					drag_move(mx, my, qual);
				else if (!fm_tree_gadget(cls, addr))
					fm_pane_gadget(cls, addr);
				break;
			case IDCMP_INTUITICKS: // only while a band is drawn
				if (banding && fm_pane_band_tick())
					draw_status();
				break;
			case IDCMP_REFRESHWINDOW:
				BeginRefresh(win);
				draw_all();
				EndRefresh(win, TRUE);
				break;
			case IDCMP_NEWSIZE:
				clear_interior(); // first: layout() draws the scrollers
				layout();
				draw_all();
				break;
			}
		}
		{ // items dropped here from another File Manager window or
		  // from Workbench; a refresh after our items were moved away
			WORD dx, dy;
			UWORD dn, dq;
			const char *dp;
			int k, from;
			while (!quit && (k = fm_ipc_next_drop(&dx, &dy, &dn, &dp,
							      &dq, &from)))
				if (k == 2)
					after_op();
				else
					receive_drop(dx, dy, dn, dp, dq, from, 0);
			while (!quit && fm_wb_next_drop(&dx, &dy, &dn, &dp, &dq))
				receive_drop(dx, dy, dn, dp, dq, 0, 1);
		}
		busy(0); // (any tree work above is done; loading keeps it)
		if (!quit && fm_pane_loading()) {
			fm_pane_step();
			if (!fm_pane_loading()) { // done: it may have selected one
				ULONG n = fm_pane_selected_count();
				if (n != state.selected) {
					state.selected = (UWORD)(n > 0xFFFF ? 0xFFFF : n);
					sync_menus();
				}
			}
			draw_status(); // running count
		}
		// Large Icons: one visible entry's icon per pass, when the
		// listing is in and no input is waiting.
		if (!quit && !fm_pane_loading()
		    && win->UserPort->mp_MsgList.lh_TailPred
		       == (struct Node *)&win->UserPort->mp_MsgList)
			fm_pane_icon_step();
		if (!quit && fm_find_active()) {
			if (!fm_find_step())
				find_finished(0);
			else
				draw_status(); // running count
		}
		busy_update(); // a listing or search may just have finished
	}
	// Drain remaining messages before closing (the port goes away).
	{
		struct IntuiMessage *msg;
		while ((msg = (struct IntuiMessage *)GetMsg(win->UserPort)))
			ReplyMsg((struct Message *)msg);
	}
	fm_pane_detach();
	fm_tree_detach();
	fm_clip_shutdown();
	fm_icons_free(); // (before icon.library closes)
	fm_assoc_shutdown();
	fm_prefs_flush(); // folder views and the divider, if they changed
	fm_busy_free();
	fm_dragimg_free();
	fm_volwatch_close();
	fm_notify_close();
	fm_wb_close();
	fm_ipc_close();
	ClearMenuStrip(win);
	CloseWindow(win);
	win = 0;
	gt_free();
	CloseLibrary((struct Library *)GfxBase);
	return 0;
}
