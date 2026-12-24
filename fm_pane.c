// fm_pane - browse pane: streamed icon / list / detail views (task 3.3).
// See fm_pane.h for the streaming and cache-window design.
#include "support/gcc8_c_support.h"
#include "fm_str.h"
#define text_at(x, y, s, c, f, b) fm_text(rp, x, y, s, c, f, b)
#define name_cmp fm_name_cmp
#include "fm_pane.h"
#include "fm_size.h"
#include "fm_provider.h"
#include "fm_ops.h"
#include "fm_sys.h"
#include "fm_icons.h"

#include <intuition/intuition.h>
#include <graphics/gfxbase.h>
#include <devices/inputevent.h>
#include <proto/intuition.h>
#include <proto/graphics.h>

// Test hook: a tiny cache forces the sliding-window path on small
// directories. 0 = use the whole entries pool.
#ifndef FM_PANE_TEST_CAP
#define FM_PANE_TEST_CAP 0
#endif

#define STEP_ENTRIES 4 // entries read per fm_pane_step()
#define SCROLLER_W 16
#define HSCROLL_H 8     // horizontal scroller under the items
#define DETAIL_MIN 48   // Details: narrower panes scroll sideways
#define ICON_COLS_CH 11 // icon cell width in characters
#define ICON_H 14       // drawn icon height in pixels
#define MAX_VOLUMES 12

#define PEN_BG 0
#define PEN_TEXT 1
// The darker of pens 1 and 2 on this screen: black is pen 2 on the 1.3
// palette but pen 1 on 2.0+ (where pen 2 is white: the Details header in
// pen 2 was invisible on KS3.2). Set by fm_pane_layout.
static UBYTE pen_dark = 2;
#define PEN_DARK pen_dark
#define PEN_LIGHT ((UBYTE)(3 - pen_dark)) // the other: icon paper
#define PEN_ACCENT 3

#define RAW_SPACE 0x40
#define RAW_UP 0x4C
#define RAW_DOWN 0x4D
#define RAW_RIGHT 0x4E
#define RAW_LEFT 0x4F

// Selection is a bitmap over directory positions, independent of the cache
// window, so it survives scrolling through directories larger than memory.
#define MAX_SEL 4096

struct pentry {
	char name[FM_MAX_NAME];
	ULONG size;
	ULONG prot;
	UWORD year;
	UBYTE month, day, hour, minute;
	UBYTE is_dir;
	UBYTE flags; // reserved for selection (task 3.4)
	UWORD dir;   // search results: offset of its directory in dirpool,
		     // NO_DIR otherwise (task 5.2)
};

#define NO_DIR 0xFFFF
// pentry.flags: bits 0-2 are scratch while sorting (selection, cursor,
// anchor); bit 7 lasts: some provider browses this file (an archive).
#define PF_ARCHIVE 0x80
// Bits 3-5 last too: at the computer root, a volume's drive kind + 1
// (FM_DRIVE_*; 0 = not a volume), for its icon (change drive-icons).
#define PF_DRIVE_SHIFT 3
#define PF_DRIVE (7 << PF_DRIVE_SHIFT)
// Bit 6, Large Icons: a "<name>.info" for this entry was in the listing.
#define PF_HASICON 0x40
#define PF_KEEP (PF_ARCHIVE | PF_DRIVE | PF_HASICON)
static int info_known; // Large Icons: PF_HASICON marks are complete
#define DIRPOOL_SIZE 2048

// Search results (task 5.2): entries from many directories; each relative
// directory name is kept once in a small pool from FM_POOL_SCRATCH.
static int results_mode;
static char results_root[FM_MAX_PATH];
static char *dirpool;
static UWORD dirpool_used;

static struct pentry *cache;
static UWORD cap;            // cache capacity in entries
static ULONG cache_base;     // directory index of cache[0]
static UWORD cache_n;        // valid entries in the cache

static char path[FM_MAX_PATH];
static const struct fm_provider_ops *prov;
static struct fm_file *dir;  // open while streaming
static ULONG count;          // entries counted so far
static int loading, error;
static int view = FM_VIEW_ICONS;
static ULONG first_row;      // first visible layout row

static UBYTE selbits[MAX_SEL / 8];
static ULONG sel_count, sel_bytes, total_bytes;
static ULONG cursor, anchor;  // keyboard cursor; range-select anchor
static int has_focus;

// What each visible cell last showed (bit 0 selected, bit 1 cursor), so a
// selection change repaints only the cells that differ instead of the pane.
#define MAX_VISIBLE 160
static UBYTE drawn[MAX_VISIBLE];
static ULONG drawn_first;    // directory index of the first visible cell
static int drawn_valid;

static struct Window *win;
static struct RastPort *rp;
static WORD px, py, pw, ph, fw, rh; // ph: the item area (above hscroller)

// Scrollers: classic proportional gadgets at the pane's right edge and,
// for Details, under the items. held: the one being dragged (MOUSEMOVE
// carries no gadget address).
static struct Image knob, hknob;
static struct PropInfo pinfo, hpinfo;
static struct Gadget scroller, hscroller;
static int scroller_added;
static struct Gadget *held;
static int hcol; // Details: first column shown

// ---- layout arithmetic ----------------------------------------------------

static WORD area_w(void) {
	return (WORD)(pw - SCROLLER_W - 2);
}

// Details rows are laid out this many columns wide (at least
// DETAIL_MIN; the pane shows cols of them from hcol).
static int detail_cols(void) {
	int cols = fw > 0 ? fm_divw(area_w(), fw) : 0;
	if (cols < DETAIL_MIN)
		cols = DETAIL_MIN;
	return cols > 99 ? 99 : cols;
}

static int hcol_max(void) {
	int cols = fw > 0 ? fm_divw(area_w(), fw) : 0;
	return view == FM_VIEW_DETAILS && detail_cols() > cols
	       ? detail_cols() - cols : 0;
}

static WORD header_h(void) {
	return (WORD)(view == FM_VIEW_DETAILS ? rh : 0);
}

static WORD cell_w(void) {
	switch (view) {
	case FM_VIEW_ICONS:
		return (WORD)(ICON_COLS_CH * fw);
	case FM_VIEW_LIST:
		return (WORD)((FM_MAX_NAME / 2 + 2) * fw); // 18 chars
	case FM_VIEW_LARGE: { // the image area and a label of ~13 chars
		WORD w = (WORD)(13 * fw);
		return w > FM_ICON_AREA_W + 8 ? w : (WORD)(FM_ICON_AREA_W + 8);
	}
	default:
		return area_w();
	}
}

static WORD cell_h(void) {
	return (WORD)(view == FM_VIEW_ICONS ? ICON_H + 3 + rh + 2
		      : view == FM_VIEW_LARGE ? FM_ICON_AREA_H + 3 + rh + 2 : rh);
}

static ULONG per_row(void) {
	WORD cw = cell_w();
	ULONG n = cw > 0 ? (ULONG)fm_divw(area_w(), cw) : 1;
	return n ? n : 1;
}

static ULONG rows_visible(void) {
	WORD ch = cell_h();
	LONG avail = ph - header_h();
	return (ch > 0 && avail > 0) ? (ULONG)fm_divw(avail, ch) : 0;
}

static ULONG rows_total(void) {
	return (count + per_row() - 1) / per_row();
}

static ULONG max_first_row(void) {
	ULONG t = rows_total(), v = rows_visible();
	return t > v ? t - v : 0;
}

// ---- cache ------------------------------------------------------------------

int fm_pane_init(void) {
	ULONG bytes = fm_pool_total(FM_POOL_ENTRIES) - fm_pool_used(FM_POOL_ENTRIES);

	cap = (UWORD)(bytes / sizeof(struct pentry));
	if (FM_PANE_TEST_CAP && cap > FM_PANE_TEST_CAP)
		cap = FM_PANE_TEST_CAP;
	if (cap < 8)
		return 0;
	cache = (struct pentry *)fm_pool_alloc(FM_POOL_ENTRIES,
					       cap * sizeof(struct pentry));
	dirpool = (char *)fm_pool_alloc(FM_POOL_SCRATCH, DIRPOOL_SIZE);
	return cache != 0 && dirpool != 0;
}

UWORD fm_pane_capacity(void) { return cap; }
ULONG fm_pane_count(void) { return count; }
int fm_pane_loading(void) { return loading; }
int fm_pane_error(void) { return error; }

static void store(ULONG index, const struct fm_entry *e) {
	struct pentry *p;
	int i;

	if (index < cache_base || index - cache_base >= cap)
		return;
	p = &cache[index - cache_base];
	for (i = 0; i < FM_MAX_NAME - 1 && e->name[i]; i++)
		p->name[i] = (char)e->name[i];
	p->name[i] = 0;
	p->size = e->size;
	p->prot = e->prot;
	p->year = e->year;
	p->month = e->month;
	p->day = e->day;
	p->hour = e->hour;
	p->minute = e->minute;
	p->is_dir = e->is_dir;
	p->flags = 0;
	p->dir = NO_DIR;
	// Enhanced systems draw archives with their own icon. Asking the
	// providers costs a name check (and a stat for "*.zip"-like names),
	// so only there, and not for search results (they live elsewhere).
	if (fm_sys_info()->enhanced && !e->is_dir && !results_mode) {
		static char ipath[FM_MAX_PATH];
		if (fm_path_join(ipath, path, p->name) == 0
		    && fm_provider_browsable(ipath))
			p->flags = PF_ARCHIVE;
	}
	if (index - cache_base >= cache_n)
		cache_n = (UWORD)(index - cache_base + 1);
}

static const struct pentry *entry_at(ULONG index) {
	if (index < cache_base || index - cache_base >= cache_n)
		return 0;
	return &cache[index - cache_base];
}

static void close_dir(void) {
	if (dir) {
		prov->closedir(dir);
		dir = 0;
	}
	loading = 0;
}

// The computer root lists the mounted volumes (no streaming needed).
static void list_volumes(void) {
	static char vname[MAX_VOLUMES][FM_MAX_NAME];
	static char vdev[MAX_VOLUMES][FM_MAX_DEV];
	int n = fm_provider_roots(vname, vdev, MAX_VOLUMES), i;
	struct fm_entry e;

	memset(&e, 0, sizeof(e));
	e.is_dir = 1;
	e.type = FM_TYPE_DIR;
	for (i = 0; i < n; i++) {
		int l = 0;
		while (vname[i][l] && l < FM_MAX_NAME - 2) {
			e.name[l] = (UBYTE)vname[i][l];
			l++;
		}
		e.name[l++] = ':';
		e.name[l] = 0;
		store(count, &e);
		if (count >= cache_base && count - cache_base < cap)
			cache[count - cache_base].flags |= (UBYTE)(
				(fm_provider_drive_kind(vdev[i]) + 1)
				<< PF_DRIVE_SHIFT);
		count++;
	}
}

// Re-stream the directory to fill the cache from directory index base
// (used when the view scrolls outside a full cache). Synchronous.
static void refill_from(ULONG base) {
	struct fm_file *d;
	struct fm_entry e;
	ULONG i = 0;

	if (!prov || loading)
		return;
	d = prov->opendir(path);
	if (!d) {
		error = prov->error();
		return;
	}
	cache_base = base;
	cache_n = 0;
	while (prov->readdir(d, &e) > 0) {
		if (i >= base)
			store(i, &e);
		i++;
		if (i >= base + cap)
			break;
	}
	prov->closedir(d);
}

// ---- sorting (task 5.1) -------------------------------------------------
// A listing that fits the cache completely (cache_base 0, every entry held)
// is sorted in place once it has been read; selection, cursor and anchor
// travel with their entries. A directory larger than the cache stays in
// disk order (it is a sliding window re-read from disk) and is reported
// as unsorted.

static int is_sel(ULONG i);

static int sort_key = FM_SORT_NONE, sort_rev, sort_dirs = 1, sort_skipped;



// "Type" from the protection bits (spec): scripts, then pure (resident)
// programs, then everything else; drawers rank first.
static int type_rank(const struct pentry *p) {
	if (p->is_dir)
		return 0;
	if (p->prot & FM_PROT_SCRIPT)
		return 1;
	if (p->prot & FM_PROT_PURE)
		return 2;
	return 3;
}

static LONG date_key(const struct pentry *p) {
	return ((((LONG)p->year * 13 + p->month) * 32 + p->day) * 24 + p->hour)
	       * 60 + p->minute;
}

static int entry_cmp(const struct pentry *a, const struct pentry *b) {
	int r = 0;
	if (sort_dirs && a->is_dir != b->is_dir) // grouping ignores direction
		return a->is_dir ? -1 : 1;
	switch (sort_key) {
	case FM_SORT_SIZE:
		r = a->size < b->size ? -1 : a->size > b->size;
		break;
	case FM_SORT_DATE: {
		LONG da = date_key(a), db = date_key(b);
		r = da < db ? -1 : da > db;
		break;
	}
	case FM_SORT_TYPE:
		r = type_rank(a) - type_rank(b);
		break;
	}
	if (r == 0)
		r = name_cmp(a->name, b->name);
	return sort_rev ? -r : r;
}

static void apply_sort(void) {
	ULONG i;
	UWORD gap, n = (UWORD)count;

	if (sort_key == FM_SORT_NONE) { // disk order: nothing to do
		sort_skipped = 0;
		return;
	}
	if (loading || count == 0)
		return;
	if (cache_base != 0 || cache_n != count) {
		sort_skipped = 1; // only part of the directory is in memory
		return;
	}
	sort_skipped = 0;
	// Carry selection/cursor/anchor in the entries through the sort.
	for (i = 0; i < count; i++)
		cache[i].flags = (UBYTE)((cache[i].flags & PF_KEEP)
					 | is_sel(i) | (i == cursor ? 2 : 0)
					 | (i == anchor ? 4 : 0));
	for (gap = (UWORD)(n / 2); gap > 0; gap /= 2) { // Shell sort
		UWORD j;
		for (j = gap; j < n; j++) {
			struct pentry tmp = cache[j];
			UWORD k = j;
			while (k >= gap && entry_cmp(&cache[k - gap], &tmp) > 0) {
				cache[k] = cache[k - gap];
				k -= gap;
			}
			cache[k] = tmp;
		}
	}
	memset(selbits, 0, sizeof(selbits));
	for (i = 0; i < count; i++) {
		if ((cache[i].flags & 1) && i < MAX_SEL)
			selbits[i >> 3] |= (UBYTE)(1 << (i & 7));
		if (cache[i].flags & 2)
			cursor = i;
		if (cache[i].flags & 4)
			anchor = i;
		cache[i].flags &= PF_KEEP;
	}
	drawn_valid = 0;
}

// View and sort for the next fm_pane_open, without drawing anything.
void fm_pane_config(int v, int key, int reverse, int dirs_first) {
	view = v;
	hcol = 0;
	sort_key = key;
	sort_rev = reverse;
	sort_dirs = dirs_first;
}

void fm_pane_set_sort(int key, int reverse, int dirs_first) {
	int was = sort_key;
	sort_key = key;
	sort_rev = reverse;
	sort_dirs = dirs_first;
	if (key == FM_SORT_NONE && was != FM_SORT_NONE && count && !results_mode
	    && path[0]) {
		// The cache was sorted in place: read the drawer again to get
		// its disk order back.
		static char again[FM_MAX_PATH];
		memcpy(again, path, FM_MAX_PATH);
		fm_pane_open(again);
		return;
	}
	apply_sort();
	fm_pane_draw();
}

int fm_pane_sort_skipped(void) {
	return sort_skipped;
}

// ---- drawing ------------------------------------------------------------------


// Hand-drawn fallback icons (no icon.library / .info needed), sized for
// hires pixels. On a 4-colour screen they use the Workbench 1.3 pens
// (orange drawer, white page, black lines); the boot screen without
// Workbench has only 2 colours, so there they are white line art.
static int colour_icons(void) {
	return rp && rp->BitMap && rp->BitMap->Depth >= 2;
}

static void box(WORD x0, WORD y0, WORD x1, WORD y1);

// A dotted outline (the drag marker; Workbench's drag look).
static void dotted_box(WORD x0, WORD y0, WORD x1, WORD y1) {
	rp->LinePtrn = 0xCCCC;
	rp->Flags |= FRST_DOT;
	rp->linpatcnt = 15;
	SetAPen(rp, PEN_TEXT);
	box(x0, y0, x1, y1);
	rp->LinePtrn = 0xFFFF;
	rp->Flags |= FRST_DOT;
	rp->linpatcnt = 15;
}

static void box(WORD x0, WORD y0, WORD x1, WORD y1) {
	Move(rp, x0, y0);
	Draw(rp, x1, y0);
	Draw(rp, x1, y1);
	Draw(rp, x0, y1);
	Draw(rp, x0, y0);
}

static void draw_drawer_icon(WORD x, WORD y) {
	WORD r = (WORD)(x + 27), b = (WORD)(y + ICON_H - 1);
	UBYTE line = colour_icons() ? PEN_DARK : PEN_TEXT;

	if (colour_icons()) {
		SetAPen(rp, PEN_ACCENT);
		RectFill(rp, x, (WORD)(y + 2), r, b);
	}
	SetAPen(rp, line);
	box(x, (WORD)(y + 2), r, b);                   // cabinet
	box((WORD)(x + 3), (WORD)(y + 5), (WORD)(r - 3), (WORD)(b - 2)); // drawer front
	SetAPen(rp, colour_icons() ? PEN_LIGHT : line);  // handle
	RectFill(rp, (WORD)(x + 10), (WORD)(y + 7), (WORD)(x + 17), (WORD)(y + 8));
}

// Volumes at the computer root, by drive kind (change drive-icons): the
// tree's pictures at the pane's icon size (28 x ICON_H).
static void draw_volume_icon(WORD x, WORD y, int kind) {
	WORD r = (WORD)(x + 27), b = (WORD)(y + ICON_H - 1), t;
	WORD cx = (WORD)(x + 14), cy = (WORD)(y + ICON_H / 2);
	int col = colour_icons();
	UBYTE line = col ? PEN_DARK : PEN_TEXT;

	switch (kind) {
	case FM_DRIVE_FLOPPY: // a disk with its shutter and label
		x = (WORD)(x + 4);
		r = (WORD)(r - 4);
		if (col) {
			SetAPen(rp, PEN_DARK);
			RectFill(rp, x, y, r, b);
		}
		SetAPen(rp, line);
		box(x, y, r, b);
		SetAPen(rp, col ? PEN_LIGHT : line);
		RectFill(rp, (WORD)(x + 6), (WORD)(y + 1), (WORD)(r - 6),
			 (WORD)(y + 4));
		box((WORD)(x + 3), (WORD)(b - 5), (WORD)(r - 3), (WORD)(b - 1));
		break;
	case FM_DRIVE_RAM: // a chip with legs
		if (col) {
			SetAPen(rp, PEN_DARK);
			RectFill(rp, (WORD)(x + 3), (WORD)(y + 3), (WORD)(r - 3),
				 (WORD)(b - 3));
		}
		SetAPen(rp, line);
		box((WORD)(x + 3), (WORD)(y + 3), (WORD)(r - 3), (WORD)(b - 3));
		for (t = (WORD)(x + 5); t < r - 4; t = (WORD)(t + 4)) {
			RectFill(rp, t, (WORD)(y + 1), (WORD)(t + 1), (WORD)(y + 2));
			RectFill(rp, t, (WORD)(b - 2), (WORD)(t + 1), (WORD)(b - 1));
		}
		break;
	case FM_DRIVE_CD: // a disc with its hole
		SetAPen(rp, line);
		DrawEllipse(rp, cx, cy, 13, (WORD)(ICON_H / 2 - 1));
		SetAPen(rp, col ? PEN_ACCENT : line);
		DrawEllipse(rp, cx, cy, 9, (WORD)(ICON_H / 2 - 3));
		SetAPen(rp, line);
		DrawEllipse(rp, cx, cy, 3, 1);
		break;
	case FM_DRIVE_NET: // a drive on a cable
		if (col) {
			SetAPen(rp, PEN_DARK);
			RectFill(rp, (WORD)(x + 2), y, (WORD)(r - 2), (WORD)(b - 5));
		}
		SetAPen(rp, line);
		box((WORD)(x + 2), y, (WORD)(r - 2), (WORD)(b - 5));
		SetAPen(rp, col ? PEN_ACCENT : line);
		RectFill(rp, (WORD)(r - 6), (WORD)(b - 7), (WORD)(r - 5),
			 (WORD)(b - 7));
		SetAPen(rp, line);
		Move(rp, cx, (WORD)(b - 4));
		Draw(rp, cx, b);
		Move(rp, x, b);
		Draw(rp, r, b);
		break;
	default: // hard disk: a flat box with a light
		if (col) {
			SetAPen(rp, PEN_DARK);
			RectFill(rp, x, (WORD)(y + 3), r, (WORD)(b - 1));
		}
		SetAPen(rp, line);
		box(x, (WORD)(y + 3), r, (WORD)(b - 1));
		Move(rp, (WORD)(x + 2), (WORD)(b - 4));
		Draw(rp, (WORD)(r - 8), (WORD)(b - 4));
		SetAPen(rp, col ? PEN_ACCENT : line);
		RectFill(rp, (WORD)(r - 5), (WORD)(b - 4), (WORD)(r - 3),
			 (WORD)(b - 4));
		break;
	}
}

// Enhanced systems (KS2.0+ with memory to spare): typed icons drawn from
// what the listing already knows - archives, scripts (s bit), icon files
// (".info") - instead of one plain page. The baseline keeps the page.
static void draw_archive_icon(WORD x, WORD y) {
	WORD r = (WORD)(x + 19), b = (WORD)(y + ICON_H - 1), z, t;
	UBYTE line = colour_icons() ? PEN_DARK : PEN_TEXT;

	if (colour_icons()) {
		SetAPen(rp, PEN_ACCENT);
		RectFill(rp, x, (WORD)(y + 1), r, b);
	}
	SetAPen(rp, line);
	box(x, (WORD)(y + 1), r, b);        // a parcel ...
	z = (WORD)(x + 10);
	Move(rp, z, (WORD)(y + 1));         // ... with a zip down the middle
	Draw(rp, z, b);
	for (t = (WORD)(y + 3); t < b; t = (WORD)(t + 2)) {
		Move(rp, (WORD)(z - 2), t);
		Draw(rp, (WORD)(z + 2), t);
	}
}

static void page_outline(WORD x, WORD y, WORD r, WORD b, UBYTE fill) {
	UBYTE line = colour_icons() ? PEN_DARK : PEN_TEXT;
	if (colour_icons()) {
		SetAPen(rp, fill);
		RectFill(rp, (WORD)(x + 1), (WORD)(y + 1), (WORD)(r - 1),
			 (WORD)(b - 1));
	}
	SetAPen(rp, line);
	box(x, y, r, b);
}

static void draw_script_icon(WORD x, WORD y) {
	WORD r = (WORD)(x + 19), b = (WORD)(y + ICON_H - 1);
	page_outline(x, y, r, b, PEN_LIGHT);
	Move(rp, (WORD)(x + 3), (WORD)(y + 3)); // a ">" prompt and a line
	Draw(rp, (WORD)(x + 6), (WORD)(y + 5));
	Draw(rp, (WORD)(x + 3), (WORD)(y + 7));
	Move(rp, (WORD)(x + 8), (WORD)(y + 7));
	Draw(rp, (WORD)(r - 3), (WORD)(y + 7));
	Move(rp, (WORD)(x + 3), (WORD)(y + 10));
	Draw(rp, (WORD)(r - 6), (WORD)(y + 10));
}

static void draw_info_icon(WORD x, WORD y) {
	WORD r = (WORD)(x + 19), b = (WORD)(y + ICON_H - 1), c = (WORD)(x + 10);
	page_outline(x, (WORD)(y + 2), r, b, PEN_ACCENT);
	RectFill(rp, (WORD)(c - 1), (WORD)(y + 4), c, (WORD)(y + 5)); // "i"
	RectFill(rp, (WORD)(c - 1), (WORD)(y + 7), c, (WORD)(b - 2));
}

static int ends_info(const char *n) {
	int l = (int)strlen(n);
	const char *t = n + l - 5;
	return l > 5 && t[0] == '.' && (t[1] | 32) == 'i' && (t[2] | 32) == 'n'
	       && (t[3] | 32) == 'f' && (t[4] | 32) == 'o';
}

static void draw_file_icon(WORD x, WORD y) {
	WORD r = (WORD)(x + 19), b = (WORD)(y + ICON_H - 1);
	UBYTE line = colour_icons() ? PEN_DARK : PEN_TEXT;

	if (colour_icons()) {
		SetAPen(rp, PEN_LIGHT);
		RectFill(rp, (WORD)(x + 1), (WORD)(y + 1), (WORD)(r - 1),
			 (WORD)(b - 1));
	}
	SetAPen(rp, line);
	Move(rp, x, y);
	Draw(rp, (WORD)(r - 6), y);         // top edge up to the fold
	Draw(rp, r, (WORD)(y + 3));         // folded corner
	Draw(rp, r, b);
	Draw(rp, x, b);
	Draw(rp, x, y);
	Move(rp, (WORD)(r - 6), y);
	Draw(rp, (WORD)(r - 6), (WORD)(y + 3));
	Draw(rp, r, (WORD)(y + 3));
	Move(rp, (WORD)(x + 3), (WORD)(y + 6)); // "text" lines
	Draw(rp, (WORD)(r - 3), (WORD)(y + 6));
	Move(rp, (WORD)(x + 3), (WORD)(y + 9));
	Draw(rp, (WORD)(r - 3), (WORD)(y + 9));
}



// Text into a row of max characters (the buffer has one more, for the NUL).
#define put(b, n, max, s) fm_append(b, n, (max) + 1, s)

static int put_2(char *b, int n, int max, UBYTE v) {
	char t[3] = { (char)('0' + v / 10 % 10), (char)('0' + v % 10), 0 };
	return put(b, n, max, t);
}

// The name a row shows: in search results the path relative to the search
// root ("Utilities/More") when it fits, otherwise the file name alone (the
// status line shows the full path of a selected result).
static const char *shown_name(const struct pentry *p, char *buf, int max) {
	int n = 0, i, len;
	if (!results_mode || p->dir == NO_DIR || !dirpool[p->dir])
		return p->name;
	for (i = p->dir; dirpool[i] && n < 95; i++)
		buf[n++] = dirpool[i];
	buf[n++] = '/';
	for (i = 0; p->name[i] && n < 126; i++)
		buf[n++] = p->name[i];
	buf[n] = 0;
	len = n;
	if (max > 0 && len > max - 1)
		return p->name; // too long with its drawer: the name alone
	return buf;
}

static void format_detail(const struct pentry *p, char *b, int cols) {
	static const char mon[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
	char pbits[9];
	int name_w = cols - 27, n = 0, i;
	char m[4];

	if (name_w < 8)
		name_w = 8;
	{
		static char nb[128];
		const char *nm = shown_name(p, nb, name_w + 1);
		for (i = 0; nm[i] && i < name_w; i++)
			b[n++] = nm[i];
	}
	while (n < name_w + 1)
		b[n++] = ' ';
	if (p->is_dir)
		n = put(b, n, cols, " Drawer");
	else {
		char sz[12];
		int k = fm_size_bytes(sz, 0, sizeof(sz), p->size, 0);
		while (k++ < 7) // right-aligned in 7 columns
			n = put(b, n, cols, " ");
		n = put(b, n, cols, sz);
	}
	n = put(b, n, cols, " ");
	fm_prot_string(p->prot, pbits);
	n = put(b, n, cols, pbits);
	n = put(b, n, cols, " ");
	if (p->month >= 1 && p->month <= 12) {
		m[0] = mon[(p->month - 1) * 3];
		m[1] = mon[(p->month - 1) * 3 + 1];
		m[2] = mon[(p->month - 1) * 3 + 2];
		m[3] = 0;
		n = put_2(b, n, cols, p->day);
		n = put(b, n, cols, "-");
		n = put(b, n, cols, m);
		n = put(b, n, cols, "-");
		n = put_2(b, n, cols, (UBYTE)(p->year % 100));
	}
	if (n > cols)
		n = cols;
	b[n] = 0;
}

static void clear_rect(WORD x, WORD y, WORD w, WORD h) {
	if (w <= 0 || h <= 0)
		return;
	SetAPen(rp, PEN_BG);
	RectFill(rp, x, y, (WORD)(x + w - 1), (WORD)(y + h - 1));
}

static int is_sel(ULONG i) {
	return i < MAX_SEL && (selbits[i >> 3] & (1 << (i & 7)));
}

void fm_pane_draw(void);

static ULONG drag_item;  // the cell under a drag (4.5): starts at its origin
static int drag_armed;
static int drag_shown;   // the marker is up: the pointer left the origin

// Per-cell state used for change-only repaints: bit 0 selected, bit 1
// keyboard cursor, bit 2 the drag & drop marker (task 4.5). The marker is
// part of the state, so dragging repaints only the two cells that change.
static UBYTE item_state(ULONG i) {
	return (UBYTE)(is_sel(i) | ((has_focus && i == cursor) ? 2 : 0)
		| (drag_armed && drag_shown && i == drag_item ? 4 : 0));
}

// Draw item `index` if it is on screen. Selected items are drawn inverse;
// the keyboard cursor (while the pane has focus) is outlined/underlined;
// the dragged item shows an "X". The X is wiped first with a clean pass
// (icons and inverse selection cover the cell otherwise), so no cell ever
// keeps a stale marker.
static void draw_item(ULONG index) {
	ULONG pr = per_row(), row = index / pr;
	const struct pentry *p;
	WORD x, y, cw = cell_w(), ch = cell_h();
	int cols = fm_divw(cw, fw);
	UBYTE st = item_state(index), fg, bg;
	int sel = st & 1, cur = (st & 2) != 0;
	int marked = (st & 4) != 0;
	UBYTE was = 0xFF; // state this cell showed before (0xFF = unknown)

	if (row < first_row || row >= first_row + rows_visible())
		return;
	x = (WORD)(px + (index % pr) * cw);
	y = (WORD)(py + header_h() + (row - first_row) * ch);
	p = entry_at(index);
	if (!p) { // outside the cache window: refilled on the next draw
		clear_rect(x, y, cw, ch);
		return;
	}
	if (drawn_valid && index >= drawn_first
		&& index - drawn_first < MAX_VISIBLE) {
		was = drawn[index - drawn_first];
		drawn[index - drawn_first] = st;
	}
	fg = sel ? PEN_BG : (p->is_dir && view != FM_VIEW_ICONS
			     && view != FM_VIEW_LARGE ? PEN_ACCENT : PEN_TEXT);
	bg = sel ? PEN_TEXT : PEN_BG;
	if (view == FM_VIEW_ICONS || view == FM_VIEW_LARGE) {
		int large = view == FM_VIEW_LARGE;
		WORD ih = large ? FM_ICON_AREA_H : ICON_H; // image area height
		WORD ix = (WORD)(x + (cw - 28) / 2);
		WORD iy = (WORD)(y + 1 + (large ? (FM_ICON_AREA_H - ICON_H) / 2 : 0));
		// The X is drawn across the icon: clear the cell whenever the
		// marker is on or was on, so taking it off leaves nothing. Large
		// icons always: a real icon replaces its placeholder, and icons
		// have transparent parts.
		if (large || marked || was == 0xFF || (was & 4))
			clear_rect(x, y, cw, ch);
		if (large && fm_icons_draw(rp, p->name,
					   (WORD)(x + (cw - FM_ICON_AREA_W) / 2),
					   (WORD)(y + 1), sel))
			; // the real icon (or its default)
		else if (p->is_dir && (p->flags & PF_DRIVE))
			draw_volume_icon(ix, iy,
					 ((p->flags & PF_DRIVE) >> PF_DRIVE_SHIFT) - 1);
		else if (p->is_dir)
			draw_drawer_icon(ix, iy);
		else if (!fm_sys_info()->enhanced)
			draw_file_icon((WORD)(ix + 4), iy);
		else if (p->flags & PF_ARCHIVE)
			draw_archive_icon((WORD)(ix + 4), iy);
		else if (p->prot & FM_PROT_SCRIPT)
			draw_script_icon((WORD)(ix + 4), iy);
		else if (ends_info(p->name))
			draw_info_icon((WORD)(ix + 4), iy);
		else
			draw_file_icon((WORD)(ix + 4), iy);
		{ // centred label, clipped to the cell
			int len = (int)strlen(p->name), c = cols - 1;
			WORD lx = x;
			if (len < c)
				lx = (WORD)(x + (cw - len * fw) / 2);
			text_at(lx, (WORD)(y + ih + 3), p->name,
				len < c ? len : c, fg, bg);
		}
		SetAPen(rp, cur ? PEN_TEXT : PEN_BG); // cursor box on/off
		box(x, y, (WORD)(x + cw - 2), (WORD)(y + ch - 1));
		if (marked) // drag marker: a dotted outline inside the cell
			dotted_box((WORD)(x + 2), (WORD)(y + 1),
				   (WORD)(x + cw - 4), (WORD)(y + ch - 2));
	} else {
		// The text covers the font's height; a row is 2 pixels taller.
		// Painted fresh (state unknown): clear that strip too, since the
		// pane is no longer blanked before a full repaint.
		if (was == 0xFF)
			clear_rect(x, (WORD)(y + ch - 2), cw, 2);
		else if ((was & 4) && !marked) // the marker's dots: off
			clear_rect(x, y, cw, ch);
		// Text views keep their last column for the drag marker, so the
		// row text never overlaps it and "X"/" " repaints it exactly.
		if (view == FM_VIEW_LIST) {
			static char b[128], nb[128];
			const char *nm = shown_name(p, nb, cols - 1);
			int l = 0;
			while (nm[l] && l < 125) {
				b[l] = nm[l];
				l++;
			}
			if (p->is_dir)
				b[l++] = '/'; // drawers marked as in AmigaDOS paths
			b[l] = 0;
			text_at(x, y, b, cols - 1, fg, bg);
		} else {
			static char line[104];
			int dc = detail_cols() - 1, i;
			format_detail(p, line, dc);
			for (i = (int)strlen(line); i < dc + 1; i++)
				line[i] = ' '; // pad: hcol may point past the text
			line[dc + 1] = 0;
			text_at(x, y, line + hcol, cols - 1, fg, bg);
		}
		text_at((WORD)(x + (cols - 1) * fw), y, " ", 1, fg, bg);
		SetAPen(rp, cur ? PEN_TEXT : PEN_BG); // cursor underline on/off
		Move(rp, x, (WORD)(y + ch - 1));
		Draw(rp, (WORD)(x + (view == FM_VIEW_LIST ? cw - fw : cw) - 1),
		     (WORD)(y + ch - 1));
		if (marked) // drag marker: a dotted outline round the row
			dotted_box(x, y, (WORD)(x + (view == FM_VIEW_LIST ? cw - fw
							      : cw) - 1),
				   (WORD)(y + ch - 1));
	}
}

// Repaint only the visible cells whose selection/cursor state changed
// since they were last drawn; falls back to a full redraw when the
// bookkeeping does not match the current scroll position.
static void refresh_changed(void) {
	ULONG first = first_row * per_row(), last, i;

	if (!drawn_valid || drawn_first != first) {
		fm_pane_draw();
		return;
	}
	last = first + rows_visible() * per_row();
	if (last > count)
		last = count;
	for (i = first; i < last && i - first < MAX_VISIBLE; i++)
		if (drawn[i - first] != item_state(i))
			draw_item(i);
}

static void update_scroller(void) {
	ULONG total = rows_total(), vis = rows_visible(), top = max_first_row();
	UWORD body = MAXBODY, pot = 0;

	if (!scroller_added)
		return;
	if (total > vis && total > 0)
		body = (UWORD)((vis * MAXBODY) / total);
	if (top > 0)
		pot = (UWORD)((first_row * MAXPOT) / top);
	if (pinfo.VertBody != body || pinfo.VertPot != pot)
		ModifyProp(&scroller, win, 0, AUTOKNOB | FREEVERT, 0, pot,
			   MAXBODY, body);
	{ // horizontal: Details wider than the pane, else a full knob
		int maxc = hcol_max(), dc = detail_cols();
		if (hcol > maxc)
			hcol = maxc;
		body = maxc ? (UWORD)(((ULONG)(dc - maxc) * MAXBODY) / dc) : MAXBODY;
		pot = maxc ? (UWORD)(((ULONG)hcol * MAXPOT) / maxc) : 0;
		if (hpinfo.HorizBody != body || hpinfo.HorizPot != pot)
			ModifyProp(&hscroller, win, 0, AUTOKNOB | FREEHORIZ, pot,
				   0, body, MAXBODY);
	}
}

// Make sure the cache covers the visible range (refilling when not
// streaming; while streaming the refill waits for the end).
static void ensure_cached(void) {
	ULONG first = first_row * per_row();
	ULONG last = (first_row + rows_visible()) * per_row();

	if (last > count)
		last = count;
	if (loading || results_mode || first >= last)
		return; // search results are never re-read from disk
	if (first >= cache_base && last <= cache_base + cache_n)
		return;
	// Centre the cache window on the visible range: the spare capacity is
	// split before and after it, so small scrolls stay inside the window.
	{
		ULONG span = last - first;
		ULONG margin = cap > span ? (cap - span) / 2 : 0;
		refill_from(first > margin ? first - margin : 0);
	}
}

void fm_pane_draw(void) {
	ULONG i, first, last;

	if (!rp)
		return;
	if (first_row > max_first_row())
		first_row = max_first_row();
	ensure_cached();
	// No clear of the whole pane first: every cell paints its own
	// background (icons clear their cell, text rows are padded), and only
	// what no cell covers is cleared below - a full clear made each
	// redraw flash (seen on real hardware).
	if (view == FM_VIEW_DETAILS) { // column header (black, or white on 2 colours)
		UBYTE hp = colour_icons() ? PEN_DARK : PEN_TEXT;
		char ind = sort_rev ? 'v' : '^'; // direction of the sorted column
		static char hl[104];
		char h[24];
		int dc = detail_cols(), i;
		for (i = 0; i < dc; i++)
			hl[i] = ' ';
		hl[dc] = 0;
		memcpy(hl, "Name", 4);
		if (sort_key == FM_SORT_NAME)
			hl[4] = ind;
		memcpy(h, "   Size Prot     Date  ", 24);
		if (sort_key == FM_SORT_SIZE) { // right-aligned column
			memcpy(h, "  Size", 6);
			h[6] = ind;
		}
		if (sort_key == FM_SORT_TYPE)
			h[12] = ind;     // "Prot^"
		if (sort_key == FM_SORT_DATE)
			h[21] = ind;     // "Date^"
		memcpy(hl + dc - 27, h, 23);
		text_at(px, py, hl + hcol, fm_divw(area_w(), fw), hp, PEN_BG);
		clear_rect(px, (WORD)(py + rh - 2), area_w(), 2); // under the text
	}
	first = first_row * per_row();
	last = (first_row + rows_visible()) * per_row();
	drawn_first = first;
	drawn_valid = 1;
	memset(drawn, 0xFF, sizeof(drawn)); // unknown until drawn
	for (i = first; i < last && i < count; i++)
		draw_item(i);
	{ // empty cells after the last entry, then the strips no cell covers
		ULONG pr = per_row();
		WORD cw = cell_w(), ch = cell_h(), top = (WORD)(py + header_h());
		WORD used_w = (WORD)(pr * cw), used_h = (WORD)(rows_visible() * ch);
		for (i = count > first ? count : first; i < last; i++)
			clear_rect((WORD)(px + (i % pr) * cw),
				   (WORD)(top + (i / pr - first_row) * ch), cw, ch);
		if (area_w() > used_w)
			clear_rect((WORD)(px + used_w), top,
				   (WORD)(area_w() - used_w), (WORD)(ph - header_h()));
		if (ph - header_h() > used_h)
			clear_rect(px, (WORD)(top + used_h), used_w,
				   (WORD)(ph - header_h() - used_h));
	}
	if (error && count == 0)
		text_at(px, (WORD)(py + header_h()), "(cannot read this directory)",
			fm_divw(area_w(), fw), PEN_TEXT, PEN_BG);
	update_scroller();
}

// ---- listing ----------------------------------------------------------------

static int reload_in_place; // re-reading the drawer shown: paint over it

// Re-listing in place (change auto-refresh): what the user had, put back
// by name as the drawer streams in again. Selected names are kept up to
// RELIST_NAMES bytes (beyond that the rest of a huge selection is lost,
// as after an operation), in a buffer taken from the scratch pool on the
// first re-list - only Kickstart 2.0+ re-lists, so the baseline pays
// nothing.
#define RELIST_NAMES 1024
static char *relist_sel;              // selected names, NUL-separated
static UWORD relist_len;
static char relist_cur[FM_MAX_NAME];  // the cursor's entry
static ULONG relist_row, relist_cursor;
static int relisting;

static void open_listing(const char *p, int keep);
static void set_sel(ULONG i, int on);
static void show_cursor(void);
static void clear_sel(void);

// An entry to select once the listing is in (a typed path to a file,
// change address-toolbar).
static char want_sel[FM_MAX_NAME];

void fm_pane_select_when_loaded(const char *name) {
	int i;
	for (i = 0; i < FM_MAX_NAME - 1 && name[i]; i++)
		want_sel[i] = name[i];
	want_sel[i] = 0;
}

// Called when the listing is complete: select want_sel if it is there.
static void select_wanted(void) {
	ULONG i;
	if (!want_sel[0])
		return;
	for (i = 0; i < count; i++) {
		const struct pentry *e = entry_at(i);
		if (e && fm_name_cmp(e->name, want_sel) == 0) {
			clear_sel();
			set_sel(i, 1);
			cursor = anchor = i;
			show_cursor();
			break;
		}
	}
	want_sel[0] = 0;
}

void fm_pane_open(const char *p) {
	relisting = 0;
	fm_icons_flush(); // another drawer (or view): its own icons
	info_known = 0;
	open_listing(p, 0);
}

int fm_pane_relist(void) {
	const struct pentry *e;
	ULONG i;

	if (results_mode || loading || !path[0] || !rp)
		return 0;
	if (!relist_sel) // none left: re-list without the selection
		relist_sel = (char *)fm_pool_alloc(FM_POOL_SCRATCH, RELIST_NAMES);
	relist_len = 0;
	for (i = 0; relist_sel && i < count && i < MAX_SEL; i++) {
		if (is_sel(i) && (e = entry_at(i)) != 0) {
			int l = (int)strlen(e->name) + 1;
			if (relist_len + l > RELIST_NAMES)
				break;
			memcpy(relist_sel + relist_len, e->name, (unsigned long)l);
			relist_len = (UWORD)(relist_len + l);
		}
	}
	e = entry_at(cursor);
	relist_cur[0] = 0;
	if (e)
		memcpy(relist_cur, e->name, FM_MAX_NAME);
	relist_row = first_row;
	relist_cursor = cursor;
	relisting = 1;
	open_listing(path, 1);
	return 1;
}

// A newly streamed entry i: selected again / the cursor again if it was.
static void relist_match(ULONG i) {
	const struct pentry *e = entry_at(i);
	UWORD o = 0;
	if (!e)
		return;
	while (o < relist_len) {
		if (strncmp(relist_sel + o, e->name, FM_MAX_NAME) == 0) {
			set_sel(i, 1);
			break;
		}
		o = (UWORD)(o + strlen(relist_sel + o) + 1);
	}
	if (relist_cur[0] && strncmp(relist_cur, e->name, FM_MAX_NAME) == 0) {
		cursor = anchor = i;
		relist_cur[0] = 0;
		relist_cursor = (ULONG)-1; // found
	}
}

static void open_listing(const char *p, int keep) {
	int i;
	// The same drawer again (after an operation, Update), at the top:
	// keep its picture and let the new listing paint over it cell by
	// cell, instead of blanking the pane first. Re-listing (keep) does
	// that wherever the pane is scrolled.
	int same = rp && !results_mode && path[0] && (first_row == 0 || keep)
		   && fm_path_same(p, path);

	close_dir();
	for (i = 0; i < FM_MAX_PATH - 1 && p[i]; i++)
		path[i] = p[i];
	path[i] = 0;
	count = 0;
	cache_base = 0;
	cache_n = 0;
	first_row = keep ? relist_row : 0;
	error = 0;
	prov = 0;
	memset(selbits, 0, sizeof(selbits));
	sel_count = sel_bytes = total_bytes = 0;
	cursor = anchor = 0;
	sort_skipped = 0;
	results_mode = 0;
	if (!path[0]) {
		list_volumes();
		apply_sort();
	} else {
		prov = fm_provider_for_path(path);
		dir = prov ? prov->opendir(path) : 0;
		if (!dir)
			error = prov ? prov->error() : FM_ERR_NOTSUP;
		else
			loading = 1;
	}
	if (same && loading) {
		reload_in_place = 1;
		drawn_first = first_row * per_row();
		drawn_valid = 1;
		memset(drawn, 0xFF, sizeof(drawn)); // every cell paints in full
		update_scroller();
	} else {
		reload_in_place = 0;
		relisting = 0;
		fm_pane_draw();
	}
}

// ---- search results (task 5.2) ----------------------------------------------

void fm_pane_results_begin(const char *root) {
	int i;
	fm_pane_open(root[0] ? root : ""); // resets selection, cache, ...
	close_dir();                       // ...but list nothing itself
	count = 0;
	cache_n = 0;
	error = 0;
	results_mode = 1;
	for (i = 0; i < FM_MAX_PATH - 1 && root[i]; i++)
		results_root[i] = root[i];
	results_root[i] = 0;
	dirpool_used = 0;
	fm_pane_draw();
}

// Offset of reldir in the pool, adding it if new; NO_DIR if it is full.
static UWORD pool_dir(const char *reldir) {
	UWORD o = 0;
	int len = (int)strlen(reldir);
	while (o < dirpool_used) {
		if (strncmp(dirpool + o, reldir, (unsigned long)len + 1) == 0)
			return o;
		o = (UWORD)(o + strlen(dirpool + o) + 1);
	}
	if (dirpool_used + len + 1 > DIRPOOL_SIZE)
		return NO_DIR;
	memcpy(dirpool + dirpool_used, reldir, (unsigned long)len + 1);
	o = dirpool_used;
	dirpool_used = (UWORD)(dirpool_used + len + 1);
	return o;
}

int fm_pane_results_add(const char *reldir, const struct fm_entry *e) {
	if (!results_mode || count >= cap)
		return 0; // shown list is full: the search only counts on
	store(count, e);
	cache[count].dir = pool_dir(reldir);
	total_bytes += e->size;
	count++;
	draw_item(count - 1); // progressive display
	update_scroller();
	return 1;
}

int fm_pane_in_results(void) {
	return results_mode;
}

int fm_pane_item_kind(ULONG index) {
	const struct pentry *p = entry_at(index);
	if (!p)
		return -1;
	return p->is_dir ? 1 : (p->flags & PF_ARCHIVE) ? 2 : 0;
}

int fm_pane_item_path(ULONG index, char *out) {
	const struct pentry *p = entry_at(index);
	if (!p)
		return FM_ERR_NOTFOUND;
	if (!results_mode)
		return fm_path_join(out, path, p->name);
	if (fm_path_join(out, results_root, "") != 0)
		return FM_ERR_NOMEM;
	if (p->dir != NO_DIR && dirpool[p->dir]
		&& fm_path_join(out, out, dirpool + p->dir) != 0)
		return FM_ERR_NOMEM;
	return fm_path_join(out, out, p->name);
}

// ---- Large Icons (change large-icons-view) -----------------------------------
// The view shows each entry with its own icon, so "<name>.info" entries
// whose object is listed are taken out of the listing once it is complete
// (and fully in memory); the object is marked PF_HASICON. An orphaned
// .info stays. The selection and cursor follow the entries they were on.

static int hide_info(void) {
	static char base[FM_MAX_NAME];
	ULONG i, j, w = 0, shift = 0;
	int removed = 0;

	info_known = 0;
	if (view != FM_VIEW_LARGE || results_mode || !path[0] || cache_base != 0
	    || cache_n != count)
		return 0;
	for (i = 0; i < count; i++)
		cache[i].flags &= (UBYTE)~PF_HASICON;
	for (i = 0; i < count; i++) { // mark objects; mark their .info (bit 0)
		int l = (int)strlen(cache[i].name);
		if (!ends_info(cache[i].name) || l <= 5)
			continue;
		memcpy(base, cache[i].name, (unsigned long)(l - 5));
		base[l - 5] = 0;
		for (j = 0; j < count; j++)
			if (j != i && fm_name_cmp(cache[j].name, base) == 0) {
				cache[j].flags |= PF_HASICON;
				cache[i].flags |= 1; // to go
				break;
			}
	}
	total_bytes = sel_count = sel_bytes = 0;
	for (i = 0; i < count; i++) { // compact; selection bits move along
		int s = is_sel(i);
		if (cache[i].flags & 1) {
			removed = 1;
			if (i < cursor)
				shift++; // the cursor's entry moves down a place
			continue;
		}
		if (w != i)
			cache[w] = cache[i];
		if (w < MAX_SEL) {
			UBYTE bit = (UBYTE)(1 << (w & 7));
			if (s) {
				selbits[w >> 3] |= bit;
				sel_count++;
				sel_bytes += cache[w].size;
			} else
				selbits[w >> 3] &= (UBYTE)~bit;
		}
		total_bytes += cache[w].size;
		w++;
	}
	for (i = w; i < count && i < MAX_SEL; i++)
		selbits[i >> 3] &= (UBYTE)~(1 << (i & 7));
	count = cache_n = (UWORD)w;
	cursor = anchor = count ? (cursor - shift < count ? cursor - shift
							  : count - 1)
				: 0;
	info_known = 1;
	return removed;
}

// The entry's .info: 1 known to exist, 0 known not to, -1 unknown.
static int has_info(const struct pentry *p) {
	if (!info_known)
		return -1;
	return (p->flags & PF_HASICON) ? 1 : 0;
}

static int icon_scan(int load) {
	ULONG i, first, last;
	if (view != FM_VIEW_LARGE || loading || results_mode || !rp || !win)
		return 0;
	first = first_row * per_row();
	last = first + rows_visible() * per_row();
	if (last > count)
		last = count;
	for (i = first; i < last; i++) {
		const struct pentry *p = entry_at(i);
		if (!p || fm_icons_state(p->name) != FM_ICON_UNKNOWN)
			continue;
		if (!load)
			return 1;
		fm_icons_load(win->WScreen, path, p->name, has_info(p), p->is_dir);
		if (drawn_valid && i >= drawn_first && i - drawn_first < MAX_VISIBLE)
			drawn[i - drawn_first] = 0xFF;
		draw_item(i);
		return 1;
	}
	return 0;
}

int fm_pane_icon_step(void) {
	return icon_scan(1);
}

int fm_pane_icons_pending(void) {
	return icon_scan(0);
}

int fm_pane_step(void) {
	struct fm_entry e;
	int n;

	if (!loading)
		return 0;
	for (n = 0; n < STEP_ENTRIES; n++) {
		LONG r = prov->readdir(dir, &e);
		if (r <= 0) {
			if (r < 0)
				error = (int)r;
			close_dir();
			break;
		}
		store(count, &e);
		total_bytes += e.size;
		count++;
		if (relisting)
			relist_match(count - 1);
		draw_item(count - 1); // progressive display
	}
	update_scroller();
	if (!loading) {
		int hid = hide_info(); // Large Icons: .info files go
		apply_sort(); // whole listing read: sort it if it all fits
		if (relisting) { // put the view back (clamped to the new count)
			if (relist_cursor != (ULONG)-1)
				cursor = anchor = count ? (relist_cursor < count
							   ? relist_cursor
							   : count - 1)
							: 0;
			if (first_row > max_first_row())
				first_row = max_first_row();
			relisting = 0;
		} else if (!sel_count)
			// A fresh listing starts at the top: the cursor otherwise
			// rode along with whatever entry happened to be read first.
			cursor = anchor = 0;
		select_wanted();
		// Sorted: the order changed, repaint it all. In disk order the
		// cells shown are already right: repaint only those whose state
		// changed (the cursor), instead of the whole pane once more.
		if (reload_in_place || hid
		    || (sort_key != FM_SORT_NONE && !sort_skipped && count > 1))
			fm_pane_draw(); // (no flash: it paints over, see there)
		else
			refresh_changed();
		reload_in_place = 0;
	}
	return loading;
}

void fm_pane_set_view(int v) {
	ULONG first_index = first_row * per_row();
	if ((v == FM_VIEW_LARGE) != (view == FM_VIEW_LARGE) && !results_mode
	    && rp) {
		// Large Icons hides .info entries the other views list: read
		// the drawer again for the new view.
		view = v;
		hcol = 0;
		fm_pane_open(path);
		return;
	}
	view = v;
	hcol = 0;
	first_row = first_index / per_row(); // keep the same entries in view
	fm_pane_draw();
}

// ---- input ------------------------------------------------------------------

static void scroll_to(LONG row) {
	if (row < 0)
		row = 0;
	if ((ULONG)row > max_first_row())
		row = (LONG)max_first_row();
	if ((ULONG)row != first_row) {
		first_row = (ULONG)row;
		fm_pane_draw();
	}
}

// ---- selection ----------------------------------------------------------------

static void set_sel(ULONG i, int on) {
	const struct pentry *p;
	UBYTE bit;

	if (i >= MAX_SEL || i >= count)
		return;
	bit = (UBYTE)(1 << (i & 7));
	if (!on == !(selbits[i >> 3] & bit))
		return;
	p = entry_at(i); // selection happens on visible, hence cached, items
	if (on) {
		selbits[i >> 3] |= bit;
		sel_count++;
		sel_bytes += p ? p->size : 0;
	} else {
		selbits[i >> 3] &= (UBYTE)~bit;
		sel_count--;
		sel_bytes -= p ? p->size : 0;
	}
}

static void clear_sel(void) {
	memset(selbits, 0, sizeof(selbits));
	sel_count = sel_bytes = 0;
}

void fm_pane_select_all(void) {
	ULONG n = count < MAX_SEL ? count : MAX_SEL, i;
	memset(selbits, 0, sizeof(selbits));
	for (i = 0; i < n; i++)
		selbits[i >> 3] |= (UBYTE)(1 << (i & 7));
	sel_count = n;
	sel_bytes = total_bytes; // exact unless the directory exceeds MAX_SEL
	refresh_changed();
}

void fm_pane_select_none(void) {
	clear_sel();
	refresh_changed();
}

ULONG fm_pane_selected_count(void) { return sel_count; }
ULONG fm_pane_selected_bytes(void) { return sel_bytes; }

int fm_pane_selected_entry(struct fm_entry *e) {
	const struct pentry *p = 0;
	ULONG i;
	int k;

	if (sel_count != 1)
		return 0;
	for (i = 0; i < MAX_SEL && i < count; i++)
		if (is_sel(i)) {
			p = entry_at(i);
			break;
		}
	if (!p)
		return 0;
	for (k = 0; k < FM_MAX_NAME - 1 && p->name[k]; k++)
		e->name[k] = (UBYTE)p->name[k];
	e->name[k] = 0;
	e->size = p->size;
	e->prot = p->prot;
	e->is_dir = p->is_dir;
	e->type = p->is_dir ? FM_TYPE_DIR : FM_TYPE_FILE;
	e->year = p->year;
	e->month = p->month;
	e->day = p->day;
	e->hour = p->hour;
	e->minute = p->minute;
	return 1;
}

// Copy cached item i into *e (pulling it into the cache if need be).
static int load_entry(ULONG i, struct fm_entry *e) {
	const struct pentry *p = entry_at(i);
	int k;
	if (!p && !loading) { // outside the cache window: bring it in
		refill_from(i);
		p = entry_at(i);
	}
	if (!p)
		return 0;
	for (k = 0; k < FM_MAX_NAME - 1 && p->name[k]; k++)
		e->name[k] = (UBYTE)p->name[k];
	e->name[k] = 0;
	e->size = p->size;
	e->prot = p->prot;
	e->is_dir = p->is_dir;
	e->type = p->is_dir ? FM_TYPE_DIR : FM_TYPE_FILE;
	return 1;
}

int fm_pane_next_selected(ULONG *index, struct fm_entry *e) {
	ULONG i;
	for (i = *index; i < MAX_SEL && i < count; i++) {
		if (!is_sel(i))
			continue;
		if (!load_entry(i, e))
			return 0;
		*index = i + 1;
		return 1;
	}
	return 0;
}

static LONG hit(WORD x, WORD y);

// Descending iteration, for operations that remove entries from this
// directory (delete, move): removing an entry only shifts the positions
// after it, so walking from the end keeps every remaining selected
// position valid even if the directory has to be re-streamed.
int fm_pane_prev_selected(ULONG *index, struct fm_entry *e) {
	ULONG i = *index;
	while (i > 0) {
		const struct pentry *p;
		int k;
		i--;
		if (!is_sel(i))
			continue;
		p = entry_at(i);
		if (!p && !loading) { // bring in a window that ends at i
			refill_from(i + 1 > cap ? i + 1 - cap : 0);
			p = entry_at(i);
		}
		if (!p)
			return 0;
		for (k = 0; k < FM_MAX_NAME - 1 && p->name[k]; k++)
			e->name[k] = (UBYTE)p->name[k];
		e->name[k] = 0;
		e->size = p->size;
		e->prot = p->prot;
		e->is_dir = p->is_dir;
		e->type = p->is_dir ? FM_TYPE_DIR : FM_TYPE_FILE;
		*index = i;
		return 1;
	}
	return 0;
}

LONG fm_pane_item_at(WORD x, WORD y) {
	return hit(x, y);
}

int fm_pane_is_selected(ULONG index) {
	return is_sel(index);
}

int fm_pane_in_area(WORD x, WORD y) {
	return x >= px && x < px + area_w() && y >= py && y < py + ph;
}

void fm_pane_set_focus(int on) {
	has_focus = on;
	if (count)
		draw_item(cursor);
}

// Scroll so the cursor's row is visible.
static void show_cursor(void) {
	ULONG row = cursor / per_row(), vis = rows_visible();
	if (row < first_row)
		first_row = row;
	else if (vis && row >= first_row + vis)
		first_row = row - vis + 1;
}

// ---- input --------------------------------------------------------------------

int fm_pane_key(UWORD code, UWORD qual) {
	int ctrl = (qual & IEQUALIFIER_CONTROL) != 0;
	int shift = (qual & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) != 0;
	LONG step, target;

	if (!count)
		return 0;
	if (code == RAW_SPACE) { // toggle the item under the cursor
		set_sel(cursor, !is_sel(cursor));
		anchor = cursor;
		draw_item(cursor);
		return 1;
	}
	switch (code) {
	case RAW_UP:
		step = -(LONG)per_row();
		break;
	case RAW_DOWN:
		step = (LONG)per_row();
		break;
	case RAW_LEFT:
		step = -1;
		break;
	case RAW_RIGHT:
		step = 1;
		break;
	default:
		return 0;
	}
	if (shift && (code == RAW_UP || code == RAW_DOWN)) // page
		step *= (LONG)(rows_visible() > 1 ? rows_visible() - 1 : 1);
	target = (LONG)cursor + step;
	if (target < 0)
		target = 0;
	if ((ULONG)target >= count)
		target = (LONG)count - 1;
	cursor = (ULONG)target;
	if (!ctrl) { // plain move selects just the cursor item (Ctrl: move only)
		clear_sel();
		set_sel(cursor, 1);
		anchor = cursor;
	}
	show_cursor(); // scrolled -> refresh_changed() redraws in full
	refresh_changed();
	return 1;
}

// Item index at window position, or -1 for empty space.
static LONG hit(WORD x, WORD y) {
	ULONG col, row, i;

	if (x < px || x >= px + area_w() || y < py + header_h() || y >= py + ph)
		return -1;
	col = (ULONG)fm_divw(x - px, cell_w());
	if (col >= per_row())
		return -1;
	row = first_row + (ULONG)fm_divw(y - py - header_h(), cell_h());
	i = row * per_row() + col;
	return i < count ? (LONG)i : -1;
}

int fm_pane_header_hit(WORD x, WORD y) {
	int cols = detail_cols(), col;
	if (view != FM_VIEW_DETAILS || y < py || y >= py + rh || x < px
		|| x >= px + area_w() || fw <= 0)
		return -1;
	col = fm_divw(x - px, fw) + hcol; // in the full-width row
	if (col < cols - 27)
		return FM_SORT_NAME;
	if (col < cols - 20)
		return FM_SORT_SIZE;
	if (col < cols - 11)
		return FM_SORT_TYPE; // the protection column
	return FM_SORT_DATE;
}

int fm_pane_click(WORD x, WORD y, UWORD qual) {
	LONG i = hit(x, y);
	int ctrl = (qual & IEQUALIFIER_CONTROL) != 0;
	int shift = (qual & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) != 0;

	if (x < px || x >= px + area_w() || y < py || y >= py + ph)
		return 0;
	if (i < 0) { // empty space: clear (Ctrl keeps the selection)
		if (!ctrl && sel_count) {
			clear_sel();
			refresh_changed();
			return 1;
		}
		return 0;
	}
	if (ctrl) {
		set_sel((ULONG)i, !is_sel((ULONG)i)); // add/remove one item
		anchor = (ULONG)i;
	} else if (shift) { // range from the anchor
		ULONG a = anchor < (ULONG)i ? anchor : (ULONG)i;
		ULONG b = anchor < (ULONG)i ? (ULONG)i : anchor, k;
		clear_sel();
		for (k = a; k <= b; k++)
			set_sel(k, 1);
	} else {
		clear_sel();
		set_sel((ULONG)i, 1);
		anchor = (ULONG)i;
	}
	cursor = (ULONG)i;
	refresh_changed();
	return 1;
}

// ---- rubber-band selection --------------------------------------------------
// Pressing on empty space and dragging draws a rectangle (complemented, so
// drawing it again erases it); the items it touches are selected live, on
// top of what was selected before when Ctrl or Shift was held. The start
// corner is kept in listing coordinates, so the band stays anchored while
// the listing scrolls: holding the pointer above or below the pane scrolls
// it a row per tick (fm_pane_band_tick).

static int band_on;
static WORD band_ax;               // start x (window)
static LONG band_ay;               // start y, in listing pixels (row 0 = 0)
static WORD band_px, band_py;      // pointer, as last reported (unclamped)
static UBYTE band_base[MAX_SEL / 8]; // selection before the band

static WORD band_top(void) { return (WORD)(py + header_h()); }

// The pointer clamped into the item area (window coordinates).
static void band_clamped(WORD *x, WORD *y) {
	*x = band_px;
	*y = band_py;
	if (*x < px)
		*x = px;
	if (*x > px + area_w() - 1)
		*x = (WORD)(px + area_w() - 1);
	if (*y < band_top())
		*y = band_top();
	if (*y > py + ph - 1)
		*y = (WORD)(py + ph - 1);
}

static void band_outline(void) {
	WORD bx, by, ay, x0, x1, y0, y1;
	LONG a = band_ay - (LONG)first_row * cell_h() + band_top();
	UBYTE mode = rp->DrawMode;

	band_clamped(&bx, &by);
	// The start corner may have scrolled out: draw to the pane's edge.
	ay = (WORD)(a < band_top() ? band_top() : a > py + ph - 1 ? py + ph - 1 : a);
	x0 = band_ax < bx ? band_ax : bx;
	x1 = band_ax < bx ? bx : band_ax;
	y0 = ay < by ? ay : by;
	y1 = ay < by ? by : ay;
	SetDrMd(rp, COMPLEMENT); // every pixel once: corners not twice
	Move(rp, x0, y0);
	Draw(rp, x1, y0);
	if (y1 > y0) {
		Move(rp, x0, y1);
		Draw(rp, x1, y1);
	}
	if (y1 - y0 > 1) {
		Move(rp, x0, (WORD)(y0 + 1));
		Draw(rp, x0, (WORD)(y1 - 1));
		if (x1 > x0) {
			Move(rp, x1, (WORD)(y0 + 1));
			Draw(rp, x1, (WORD)(y1 - 1));
		}
	}
	SetDrMd(rp, mode);
}

// Select the visible items the band touches (plus the base selection);
// items scrolled out keep what they had when they were last in view.
static void band_apply(void) {
	ULONG pr = per_row(), first = first_row * pr, last, i, row;
	WORD cw = cell_w(), ch = cell_h(), bx, by;
	LONG cy, y0, y1, iy;
	WORD x0, x1, cx;

	band_clamped(&bx, &by);
	cy = (LONG)(by - band_top()) + (LONG)first_row * ch;
	y0 = band_ay < cy ? band_ay : cy;
	y1 = band_ay < cy ? cy : band_ay;
	x0 = band_ax < bx ? band_ax : bx;
	x1 = band_ax < bx ? bx : band_ax;
	last = first + rows_visible() * pr;
	if (last > count)
		last = count;
	for (i = first; i < last && i < MAX_SEL; i++) {
		int in, want;
		row = i / pr;
		cx = (WORD)(px + (i % pr) * cw);
		iy = (LONG)row * ch;
		in = x0 <= cx + cw - 1 && x1 >= cx && y0 <= iy + ch - 1 && y1 >= iy;
		want = in || (band_base[i >> 3] & (1 << (i & 7)));
		if (!want != !is_sel(i))
			set_sel(i, want);
		if (in)
			cursor = i;
	}
	refresh_changed();
}

int fm_pane_band_start(WORD x, WORD y, UWORD qual) {
	int add = (qual & (IEQUALIFIER_CONTROL | IEQUALIFIER_LSHIFT
			   | IEQUALIFIER_RSHIFT)) != 0;
	if (x < px || x >= px + area_w() || y < band_top() || y >= py + ph
	    || hit(x, y) >= 0)
		return 0;
	if (!add)
		clear_sel();
	memcpy(band_base, selbits, sizeof(band_base));
	refresh_changed();
	band_ax = band_px = x;
	band_py = y;
	band_ay = (LONG)(y - band_top()) + (LONG)first_row * cell_h();
	band_on = 1;
	band_outline();
	return 1;
}

int fm_pane_band_move(WORD x, WORD y) {
	ULONG before = sel_count;
	WORD ox, oy, nx, ny, sx = band_px, sy = band_py;

	if (!band_on)
		return 0;
	band_clamped(&ox, &oy);
	band_px = x;
	band_py = y;
	band_clamped(&nx, &ny);
	if (nx == ox && ny == oy)
		return 0; // e.g. moving further outside: the tick scrolls
	band_px = sx; // erase at the old corner ...
	band_py = sy;
	band_outline();
	band_px = x;  // ... select and draw at the new one
	band_py = y;
	band_apply();
	band_outline();
	return sel_count != before;
}

int fm_pane_band_tick(void) {
	ULONG before = sel_count;
	int dir = band_py < band_top() ? -1 : band_py > py + ph - 1 ? 1 : 0;

	if (!band_on || !dir)
		return 0;
	if ((dir < 0 && first_row == 0) || (dir > 0 && first_row >= max_first_row()))
		return 0;
	band_outline(); // erase before the pane repaints
	first_row = (ULONG)((LONG)first_row + dir);
	fm_pane_draw();
	band_apply();
	band_outline();
	return sel_count != before;
}

void fm_pane_band_end(void) {
	if (!band_on)
		return;
	band_outline();
	band_on = 0;
	anchor = cursor;
}

// ---- drag & drop (task 4.5) -------------------------------------------------
// Pressing on a selected item arms a drag; fm_ui forwards MOUSEMOVE/
// SELECTUP while the button is still down. The dragged origin gets an "X"
// marker over its cell, repainted only when it moves.


// Index of the item at (x, y), or -1: lets the UI tell a click from a drag.
LONG fm_pane_drag_origin(void) {
	return drag_armed ? (LONG)drag_item : -1;
}

int fm_pane_drag_start(WORD x, WORD y) {
	LONG i = hit(x, y);

	if (i < 0 || !is_sel((ULONG)i))
		return 0;
	drag_armed = 1;
	drag_item = (ULONG)i;
	drag_shown = 0; // nothing drawn for a plain click
	return 1;
}

// The marker shows once the pointer leaves the item it started on and
// follows it over cells: only the cells that change are repainted.
int fm_pane_drag_move(WORD x, WORD y) {
	LONG i = hit(x, y);

	ULONG old;

	if (i < 0 || (ULONG)i == drag_item)
		return 0;
	// Move the marker first: item_state() derives the X from drag_item,
	// so repainting the old cell before the move would paint it again.
	old = drag_item;
	drag_item = (ULONG)i;
	if (drag_shown)
		draw_item(old);   // marker off the old cell
	drag_shown = 1;
	draw_item(drag_item);     // marker on the new cell
	return 1;
}

void fm_pane_drag_cancel(void) {
	if (!drag_armed)
		return;
	drag_armed = 0;
	if (drag_shown)
		draw_item(drag_item); // marker off
	drag_shown = 0;
}

static int drag_scroll_tick; // events since the last auto-scroll step

int fm_pane_drag_scroll(WORD y) {
	LONG vis = (LONG)rows_visible();

	drag_scroll_tick++;
	if (vis < 2 || !count || y < py || y >= py + ph)
		return 0;
	if (drag_scroll_tick % 4) // step every fourth move: not frantic
		return 0;
	// Only the edge rows scroll, so a drag can start anywhere without the
	// listing running away under the pointer.
	if (y < (WORD)(py + header_h() + cell_h())) { // top row: scroll up
		if (first_row == 0)
			return 0;
		first_row--;
	} else if (y >= (WORD)(py + header_h() + (vis - 1) * cell_h())) {
		// bottom row: scroll down
		if ((ULONG)first_row >= max_first_row())
			return 0;
		first_row++;
	} else
		return 0;
	ensure_cached();
	fm_pane_draw(); // X marker state travels with drawn[] bookkeeping
	return 1;
}

int fm_pane_gadget(ULONG cls, APTR address) {
	struct Gadget *g;
	ULONG top;

	if (!scroller_added)
		return 0;
	if (cls == IDCMP_GADGETDOWN || cls == IDCMP_GADGETUP) {
		if (address != (APTR)&scroller && address != (APTR)&hscroller)
			return 0;
		g = (struct Gadget *)address;
		held = cls == IDCMP_GADGETDOWN ? g : 0;
	} else if (cls == IDCMP_MOUSEMOVE && held) {
		g = held;
	} else {
		return 0;
	}
	if (g == &hscroller) {
		int maxc = hcol_max(), c;
		c = maxc ? (int)(((ULONG)hpinfo.HorizPot * maxc + MAXPOT / 2) / MAXPOT)
			 : 0;
		if (c != hcol) {
			hcol = c;
			fm_pane_draw();
		}
		return 1;
	}
	top = max_first_row();
	scroll_to((LONG)(((ULONG)pinfo.VertPot * top + MAXPOT / 2) / MAXPOT));
	return 1;
}

// ---- window attachment --------------------------------------------------------

void fm_pane_layout(struct Window *w, WORD x, WORD y, WORD width, WORD h,
		    WORD font_w, WORD row_h) {
	win = w;
	rp = w->RPort;
	px = x;
	py = y;
	pw = width;
	ph = (WORD)(h - HSCROLL_H - 1); // items; the hscroller below them
	if (w->WScreen && w->WScreen->ViewPort.ColorMap) {
		struct ColorMap *cm = w->WScreen->ViewPort.ColorMap;
		ULONG c1 = (ULONG)GetRGB4(cm, 1), c2 = (ULONG)GetRGB4(cm, 2);
		ULONG l1 = ((c1 >> 8) & 15) * 3 + ((c1 >> 4) & 15) * 6 + (c1 & 15);
		ULONG l2 = ((c2 >> 8) & 15) * 3 + ((c2 >> 4) & 15) * 6 + (c2 & 15);
		pen_dark = (UBYTE)(l2 <= l1 ? 2 : 1);
	}
	fw = font_w;
	rh = row_h;

	if (scroller_added) {
		RemoveGadget(win, &hscroller);
		RemoveGadget(win, &scroller);
	}
	held = 0;
	memset(&scroller, 0, sizeof(scroller));
	memset(&pinfo, 0, sizeof(pinfo));
	pinfo.Flags = AUTOKNOB | FREEVERT;
	pinfo.HorizBody = MAXBODY;
	pinfo.VertBody = MAXBODY;
	scroller.LeftEdge = (WORD)(x + width - SCROLLER_W);
	scroller.TopEdge = y;
	scroller.Width = SCROLLER_W;
	scroller.Height = h;
	scroller.Flags = GFLG_GADGHNONE;
	scroller.Activation = GACT_RELVERIFY | GACT_IMMEDIATE | GACT_FOLLOWMOUSE;
	scroller.GadgetType = GTYP_PROPGADGET;
	scroller.GadgetRender = (APTR)&knob;
	scroller.SpecialInfo = (APTR)&pinfo;
	hscroller = scroller;
	hpinfo = pinfo;
	hpinfo.Flags = AUTOKNOB | FREEHORIZ;
	hscroller.LeftEdge = x;
	hscroller.TopEdge = (WORD)(y + h - HSCROLL_H);
	hscroller.Width = area_w();
	hscroller.Height = HSCROLL_H;
	hscroller.GadgetRender = (APTR)&hknob;
	hscroller.SpecialInfo = (APTR)&hpinfo;
	AddGadget(win, &scroller, (UWORD)~0);
	AddGadget(win, &hscroller, (UWORD)~0);
	scroller_added = 1;
	RefreshGadgets(&scroller, win, 0);
	if (hcol > hcol_max())
		hcol = hcol_max();
	update_scroller();
}

void fm_pane_detach(void) {
	close_dir();
	if (scroller_added && win) {
		RemoveGadget(win, &hscroller);
		RemoveGadget(win, &scroller);
	}
	scroller_added = 0;
	win = 0;
	rp = 0;
}
