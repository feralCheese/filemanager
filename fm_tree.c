// fm_tree - directory treeview model and drawing (task 3.2). See fm_tree.h.
#include "support/gcc8_c_support.h"
#include "fm_str.h"
#define name_cmp fm_name_cmp // AmigaDOS names: case-insensitive
#define lower fm_lower
#include "fm_tree.h"
#include "fm_prefs.h"
#include "fm_ops.h"
#include "fm_sys.h"

#include <intuition/intuition.h>
#include <graphics/gfxbase.h>
#include <proto/intuition.h>
#include <proto/graphics.h>

#define NONE 0xFFFF

#define TN_EXPANDED 0x01
#define TN_LOADED   0x02 // children have been read at least once
#define TN_SEEN     0x04 // scratch flag for refresh merging
#define TN_VOLUME   0x08
#define TN_ERROR    0x10 // last read failed
#define TN_ARCHIVE  0x20 // a file another provider browses ("x.zip/")

#define MAX_VOLUMES 12

struct tnode {
	char name[FM_MAX_NAME];  // volume name (no ':') or directory name
	char dev[FM_MAX_DEV];    // volumes: drive ("DF0"), else ""
	UWORD parent, child, next;
	UBYTE depth, flags;
};

// Volumes' drive kinds (FM_DRIVE_*, change drive-icons), beside the nodes
// rather than in them: only the root's children need one, and a byte per
// node would cost the baseline tree nodes. Set by load_volumes.
static struct { UWORD node; UBYTE kind; } vol_kind[MAX_VOLUMES];
static int nvol_kind;

static int drive_of(UWORD n) {
	int i;
	for (i = 0; i < nvol_kind; i++)
		if (vol_kind[i].node == n)
			return vol_kind[i].kind;
	return FM_DRIVE_HD;
}

static struct tnode *nodes;  // carved from FM_POOL_TREE
static UWORD *visible;       // flattened rows, rebuilt on each change
static UWORD nmax, nused, free_head, nvisible;
static UWORD selected, top_row;
static UWORD hover;        // node boxed while a drag passes over (NONE = off)
static int last_err;
static char err_path[FM_MAX_PATH];

static struct RastPort *rp;
static WORD px, py, pw, ph, fw, rh; // ph: the rows (above the hscroller)
static WORD th; // text line height (font + 2); rows may be taller

// Horizontal scroller under the rows: deep or long names scroll sideways.
#define HSCROLL_H 8
static struct Window *twin;
static struct Gadget hsb;
static struct PropInfo hpi;
static struct Image hknob;
static int hsb_added, hsb_held;
static WORD hcol;   // first character column shown
static WORD maxcol; // columns the widest expanded row needs past the width

// ---- node pool --------------------------------------------------------------

static UWORD node_alloc(void) {
	UWORD n = free_head;
	if (n == NONE)
		return NONE;
	free_head = nodes[n].next;
	memset(&nodes[n], 0, sizeof(nodes[n]));
	nodes[n].parent = nodes[n].child = nodes[n].next = NONE;
	nused++;
	return n;
}

// Free n and its whole subtree (not n's siblings).
static void node_free_tree(UWORD n) {
	UWORD c = nodes[n].child;
	while (c != NONE) {
		UWORD next = nodes[c].next;
		node_free_tree(c);
		c = next;
	}
	nodes[n].next = free_head;
	free_head = n;
	nused--;
}

UWORD fm_tree_nodes_used(void) { return nused; }
UWORD fm_tree_nodes_max(void) { return nmax; }



static UWORD find_child(UWORD parent, const char *name) {
	UWORD c;
	for (c = nodes[parent].child; c != NONE; c = nodes[c].next)
		if (name_cmp(nodes[c].name, name) == 0)
			return c;
	return NONE;
}

// Insert a new child in name order. Returns NONE when out of nodes.
static UWORD add_child(UWORD parent, const char *name) {
	UWORD n = node_alloc(), *link;
	int i;

	if (n == NONE)
		return NONE;
	for (i = 0; i < FM_MAX_NAME - 1 && name[i]; i++)
		nodes[n].name[i] = name[i];
	nodes[n].name[i] = 0;
	nodes[n].parent = parent;
	nodes[n].depth = (UBYTE)(nodes[parent].depth + 1);
	link = &nodes[parent].child;
	while (*link != NONE && name_cmp(nodes[*link].name, name) < 0)
		link = &nodes[*link].next;
	nodes[n].next = *link;
	*link = n;
	return n;
}

static int is_ancestor(UWORD a, UWORD n) {
	while (n != NONE) {
		if (n == a)
			return 1;
		n = nodes[n].parent;
	}
	return 0;
}

// Unlink child c from its parent and free its subtree. Keeps the selection
// valid by moving it to the parent if it was inside the removed branch.
static void remove_child(UWORD c) {
	UWORD p = nodes[c].parent, *link = &nodes[p].child;
	while (*link != c)
		link = &nodes[*link].next;
	*link = nodes[c].next;
	if (is_ancestor(c, selected))
		selected = p;
	node_free_tree(c);
}

// ---- paths ------------------------------------------------------------------

// Path of node n into out (FM_MAX_PATH); "" for the root.
static void node_path(UWORD n, char *out) {
	UWORD chain[24];
	int depth = 0, i;

	out[0] = 0;
	while (n != 0 && n != NONE && depth < 24) { // node 0 is the root
		chain[depth++] = n;
		n = nodes[n].parent;
	}
	for (i = depth - 1; i >= 0; i--) {
		UWORD c = chain[i];
		if (nodes[c].flags & TN_VOLUME) {
			// Volume roots are "Name:"; later parts are joined with
			// '/' by fm_path_join (none after a ':').
			int l = 0;
			const char *v = nodes[c].name;
			while (*v && l < FM_MAX_PATH - 2)
				out[l++] = *v++;
			out[l++] = ':';
			out[l] = 0;
		} else {
			fm_path_join(out, out, nodes[c].name);
			if (nodes[c].flags & TN_ARCHIVE) {
				// Its contents are "<file>/...": the node is the
				// location inside, not the file.
				int l = (int)strlen(out);
				if (l < FM_MAX_PATH - 1) {
					out[l++] = '/';
					out[l] = 0;
				}
			}
		}
	}
}

int fm_tree_selected_path(char *out) {
	node_path(selected, out);
	return selected != 0;
}

void fm_tree_node_path(UWORD n, char *out) {
	node_path(n, out);
}

void fm_tree_select_node(UWORD n) {
	if (n == selected || n == FM_TREE_NO_NODE)
		return;
	selected = n;
	fm_tree_draw();
}

static void expand(UWORD n);

// Select the node for path, loading and expanding the levels on the way
// ("Vol:a/b" -> Vol, a, b). Returns 1 if the whole path was found.
int fm_tree_reveal(const char *path) {
	char comp[FM_MAX_NAME];
	UWORD n;
	int i = 0, k;

	// Volume part up to ':'.
	for (k = 0; path[i] && path[i] != ':' && k < FM_MAX_NAME - 1; i++)
		comp[k++] = path[i];
	comp[k] = 0;
	if (path[i] != ':')
		return 0;
	i++;
	n = find_child(0, comp);
	if (n == NONE)
		return 0;
	while (path[i]) {
		for (k = 0; path[i] && path[i] != '/' && k < FM_MAX_NAME - 1; i++)
			comp[k++] = path[i];
		comp[k] = 0;
		if (path[i] == '/')
			i++;
		if (!k)
			continue;
		expand(n); // reads the level if it has not been read yet
		n = find_child(n, comp);
		if (n == NONE)
			return 0;
	}
	selected = n;
	return 1;
}

int fm_tree_select_path(const char *path) {
	// Depth-first over every node in the tree (expanded or not).
	char buf[FM_MAX_PATH];
	UWORD n = 0;
	while (n != NONE) {
		node_path(n, buf);
		if (fm_path_same(buf, path)) {
			selected = n;
			return 1;
		}
		if (nodes[n].child != NONE) {
			n = nodes[n].child;
			continue;
		}
		while (n != NONE && nodes[n].next == NONE)
			n = nodes[n].parent;
		if (n != NONE)
			n = nodes[n].next;
	}
	return 0;
}

int fm_tree_last_error(const char **path) {
	if (path)
		*path = err_path;
	return last_err;
}

// ---- reading ------------------------------------------------------------------

static int read_failed(UWORD n, const char *path, int err) {
	int i;
	for (i = 0; i < FM_MAX_PATH - 1 && path[i]; i++)
		err_path[i] = path[i];
	err_path[i] = 0;
	last_err = err;
	nodes[n].flags |= TN_ERROR;
	return err;
}

// (Re)read the subdirectories of n, merging with existing children so the
// expansion state of survivors is kept. Returns 0 or FM_ERR_*.
static int load_children(UWORD n) {
	char path[FM_MAX_PATH];
	static char cpath[FM_MAX_PATH];
	const struct fm_provider_ops *p;
	struct fm_entry e;
	struct fm_file *d;
	UWORD c, next;
	LONG r;
	int full = 0;

	node_path(n, path);
	p = fm_provider_for_path(path);
	if (!p)
		return read_failed(n, path, FM_ERR_NOTSUP);
	d = p->opendir(path);
	if (!d)
		return read_failed(n, path, p->error());
	for (c = nodes[n].child; c != NONE; c = nodes[c].next)
		nodes[c].flags &= ~TN_SEEN;
	while ((r = p->readdir(d, &e)) > 0) {
		int archive = 0;
		if (!e.is_dir) {
			// Files some provider browses (archives) are nodes too.
			if (fm_path_join(cpath, path, (const char *)e.name)
			    || !fm_provider_browsable(cpath))
				continue;
			archive = 1;
		}
		c = find_child(n, (const char *)e.name);
		if (c == NONE)
			c = add_child(n, (const char *)e.name);
		if (c == NONE) {
			full = 1; // out of nodes: show what fits
			break;
		}
		nodes[c].flags |= TN_SEEN;
		if (archive)
			nodes[c].flags |= TN_ARCHIVE;
	}
	p->closedir(d);
	// Drop children that vanished - unless the walk stopped early, when
	// unvisited ones were simply not reached.
	for (c = full ? NONE : nodes[n].child; c != NONE; c = next) {
		next = nodes[c].next;
		if (!(nodes[c].flags & TN_SEEN))
			remove_child(c);
	}
	nodes[n].flags = (UBYTE)((nodes[n].flags | TN_LOADED) & ~TN_ERROR);
	return r < 0 ? read_failed(n, path, (int)r) : 0;
}

// What the last load_volumes() changed (fm_tree_refresh_volumes).
static int vol_changed;
static char vol_added[FM_MAX_NAME], vol_removed[FM_MAX_NAME];

static void copy_name(char *dst, const char *src) {
	int i;
	for (i = 0; i < FM_MAX_NAME - 1 && src[i]; i++)
		dst[i] = src[i];
	dst[i] = 0;
}

// Merge the providers' roots (mounted volumes) into the root's children.
static void load_volumes(void) {
	static char vname[MAX_VOLUMES][FM_MAX_NAME];
	static char vdev[MAX_VOLUMES][FM_MAX_DEV];
	int n = fm_provider_roots(vname, vdev, MAX_VOLUMES), i;
	UWORD c, next;

	vol_changed = 0;
	vol_added[0] = vol_removed[0] = 0;
	nvol_kind = 0;
	for (c = nodes[0].child; c != NONE; c = nodes[c].next)
		nodes[c].flags &= ~TN_SEEN;
	for (i = 0; i < n; i++) {
		c = find_child(0, vname[i]);
		if (c == NONE) {
			c = add_child(0, vname[i]);
			if (c != NONE) {
				vol_changed = 1;
				if (!vol_added[0])
					copy_name(vol_added, vname[i]);
			}
		}
		if (c == NONE)
			break;
		nodes[c].flags |= TN_SEEN | TN_VOLUME;
		// From the drive's device node, once per volume list (memory
		// only, no disk access).
		if (nvol_kind < MAX_VOLUMES) {
			vol_kind[nvol_kind].node = c;
			vol_kind[nvol_kind++].kind =
				(UBYTE)fm_provider_drive_kind(vdev[i]);
		}
		{
			int k, same = 1;
			for (k = 0; k < FM_MAX_DEV && same; k++)
				same = nodes[c].dev[k] == vdev[i][k];
			if (!same) {
				memcpy(nodes[c].dev, vdev[i], FM_MAX_DEV);
				vol_changed = 1; // the same disk, in another drive
			}
		}
	}
	for (c = nodes[0].child; c != NONE; c = next) {
		next = nodes[c].next;
		if (!(nodes[c].flags & TN_SEEN)) {
			vol_changed = 1;
			if (!vol_removed[0])
				copy_name(vol_removed, nodes[c].name);
			remove_child(c);
		}
	}
	nodes[0].flags |= TN_LOADED | TN_EXPANDED;
}

int fm_tree_refresh_volumes(char *added, char *removed) {
	UWORD before = selected;

	load_volumes();
	if (added)
		copy_name(added, vol_added);
	if (removed)
		copy_name(removed, vol_removed);
	return (vol_changed ? 1 : 0) | (selected != before ? 2 : 0);
}

static void refresh_node(UWORD n) {
	UWORD c;
	if (!(nodes[n].flags & TN_EXPANDED))
		return;
	if (n == 0)
		load_volumes();
	else
		load_children(n);
	// Children are re-read first (no directory handle held while
	// recursing), then expanded children are refreshed in turn.
	for (c = nodes[n].child; c != NONE; c = nodes[c].next)
		refresh_node(c);
}

int fm_tree_init(void) {
	hover = NONE; // not 0: node 0 is the computer root
	ULONG bytes = fm_pool_total(FM_POOL_TREE) - fm_pool_used(FM_POOL_TREE);
	UWORD i;

	nmax = (UWORD)(bytes / (sizeof(struct tnode) + sizeof(UWORD)));
	if (nmax < 8)
		return 0;
	nodes = (struct tnode *)fm_pool_alloc(FM_POOL_TREE,
					      nmax * sizeof(struct tnode));
	visible = (UWORD *)fm_pool_alloc(FM_POOL_TREE, nmax * sizeof(UWORD));
	if (!nodes || !visible)
		return 0;
	for (i = 0; i < nmax; i++)
		nodes[i].next = (UWORD)(i + 1 < nmax ? i + 1 : NONE);
	free_head = 0;
	nused = 0;
	node_alloc(); // node 0: the computer root
	fm_tree_set_root_name(fm_prefs_computer_name());
	selected = 0;
	top_row = 0;
	load_volumes();
	return 1;
}

static void scroll_to_selected(void);

int fm_tree_select_parent(void) {
	if (selected == 0 || selected == NONE)
		return 0;
	selected = nodes[selected].parent;
	scroll_to_selected();
	return 1;
}

int fm_tree_refresh_selected(void) {
	// Only a level that has been read: an unread one is read on expand.
	if (selected == 0 || selected == NONE
	    || !(nodes[selected].flags & TN_LOADED))
		return 0;
	return load_children(selected);
}

int fm_tree_refresh(void) {
	UWORD before = selected;
	last_err = 0;
	refresh_node(0);
	return selected != before;
}

// ---- view -------------------------------------------------------------------

static void flatten(void) {
	// Depth-first walk of expanded nodes, without recursion.
	UWORD n = 0;
	nvisible = 0;
	while (n != NONE && nvisible < nmax) {
		visible[nvisible++] = n;
		if ((nodes[n].flags & TN_EXPANDED) && nodes[n].child != NONE) {
			n = nodes[n].child;
			continue;
		}
		while (n != NONE && nodes[n].next == NONE)
			n = nodes[n].parent;
		if (n != NONE)
			n = nodes[n].next;
	}
}

static int row_of(UWORD n) {
	int i;
	for (i = 0; i < nvisible; i++)
		if (visible[i] == n)
			return i;
	return -1;
}

static int rows_fit(void) {
	return rh > 0 ? fm_divw(ph, rh) : 0;
}

static void scroll_to_selected(void) {
	int r = row_of(selected), fit = rows_fit();
	if (r < 0 || fit <= 0)
		return;
	if (r < top_row)
		top_row = (UWORD)r;
	else if (r >= top_row + fit)
		top_row = (UWORD)(r - fit + 1);
	if (top_row + fit > nvisible)
		top_row = (UWORD)(nvisible > fit ? nvisible - fit : 0);
}

void fm_tree_layout(struct Window *win, WORD x, WORD y, WORD w, WORD h,
		    WORD font_w, WORD row_h, WORD text_h) {
	twin = win;
	rp = win->RPort;
	px = x;
	py = y;
	pw = w;
	ph = (WORD)(h - HSCROLL_H - 1);
	if (hsb_added)
		RemoveGadget(win, &hsb);
	memset(&hsb, 0, sizeof(hsb));
	memset(&hpi, 0, sizeof(hpi));
	hpi.Flags = AUTOKNOB | FREEHORIZ;
	hpi.HorizBody = MAXBODY;
	hpi.VertBody = MAXBODY;
	hsb.LeftEdge = x;
	hsb.TopEdge = (WORD)(y + h - HSCROLL_H);
	hsb.Width = w;
	hsb.Height = HSCROLL_H;
	hsb.Flags = GFLG_GADGHNONE;
	hsb.Activation = GACT_RELVERIFY | GACT_IMMEDIATE | GACT_FOLLOWMOUSE;
	hsb.GadgetType = GTYP_PROPGADGET;
	hsb.GadgetRender = (APTR)&hknob;
	hsb.SpecialInfo = (APTR)&hpi;
	AddGadget(win, &hsb, (UWORD)~0);
	RefreshGList(&hsb, win, 0, 1);
	hsb_added = 1;
	hsb_held = 0;
	fw = font_w;
	rh = row_h;
	th = text_h < row_h ? text_h : row_h;
}

// ---- row drawing ---------------------------------------------------------
// Windows-style: a drawn expander (">" collapsed, "v" expanded, in the
// one-character column at the node's depth, so clicks work as before),
// a small icon for the kind of node, then the label.

#define TICON_W 12 // icon width in pixels
#define PEN_DARK 2
#define PEN_ACCENT 3

static int tree_colour(void) {
	return rp && rp->BitMap && rp->BitMap->Depth >= 2;
}

static void tbox(WORD x0, WORD y0, WORD x1, WORD y1) {
	Move(rp, x0, y0);
	Draw(rp, x1, y0);
	Draw(rp, x1, y1);
	Draw(rp, x0, y1);
	Draw(rp, x0, y0);
}

static void draw_expander(WORD x, WORD ym, int open, UBYTE pen) {
	SetAPen(rp, pen);
	if (open) { // "v"
		Move(rp, (WORD)(x + 1), (WORD)(ym - 2));
		Draw(rp, (WORD)(x + 4), (WORD)(ym + 1));
		Draw(rp, (WORD)(x + 7), (WORD)(ym - 2));
		Move(rp, (WORD)(x + 1), (WORD)(ym - 1));
		Draw(rp, (WORD)(x + 4), (WORD)(ym + 2));
		Draw(rp, (WORD)(x + 7), (WORD)(ym - 1));
	} else { // ">"
		Move(rp, (WORD)(x + 2), (WORD)(ym - 3));
		Draw(rp, (WORD)(x + 5), ym);
		Draw(rp, (WORD)(x + 2), (WORD)(ym + 3));
		Move(rp, (WORD)(x + 3), (WORD)(ym - 3));
		Draw(rp, (WORD)(x + 6), ym);
		Draw(rp, (WORD)(x + 3), (WORD)(ym + 3));
	}
}

// kind: 0 computer, 1 floppy, 2 hard disk, 3 RAM disk, 4 drawer, 5 archive,
// 6 CD/DVD, 7 network or host drive
static void draw_ticon(WORD x, WORD y, WORD h, int kind, UBYTE fg, int sel) {
	WORD b = (WORD)(y + h - 1), r = (WORD)(x + TICON_W - 1), t;
	int fill = tree_colour() && !sel;
	switch (kind) {
	case 0: // monitor on a stand
		if (fill) {
			SetAPen(rp, PEN_DARK);
			RectFill(rp, (WORD)(x + 1), (WORD)(y + 1), (WORD)(r - 1),
				 (WORD)(b - 4));
		}
		SetAPen(rp, fg);
		tbox(x, y, r, (WORD)(b - 3));
		Move(rp, (WORD)(x + 5), (WORD)(b - 2));
		Draw(rp, (WORD)(x + 6), (WORD)(b - 2));
		Move(rp, (WORD)(x + 3), b);
		Draw(rp, (WORD)(r - 3), b);
		break;
	case 1: // floppy: square with a shutter
		if (fill) {
			SetAPen(rp, PEN_DARK);
			RectFill(rp, (WORD)(x + 2), y, (WORD)(r - 1), b);
		}
		SetAPen(rp, fg);
		tbox((WORD)(x + 1), y, r, b);
		if (fill)
			SetAPen(rp, 1);
		RectFill(rp, (WORD)(x + 4), (WORD)(y + 1), (WORD)(r - 3),
			 (WORD)(y + 3));
		SetAPen(rp, fg);
		Move(rp, (WORD)(x + 3), (WORD)(b - 2));
		Draw(rp, (WORD)(r - 2), (WORD)(b - 2));
		break;
	case 2: // hard disk: flat box with a light
	case 3: // RAM disk: a chip with legs
		if (kind == 2) {
			if (fill) {
				SetAPen(rp, PEN_DARK);
				RectFill(rp, x, (WORD)(y + 2), r, (WORD)(b - 1));
			}
			SetAPen(rp, fg);
			tbox(x, (WORD)(y + 2), r, (WORD)(b - 1));
			if (fill)
				SetAPen(rp, PEN_ACCENT);
			RectFill(rp, (WORD)(r - 3), (WORD)(b - 3), (WORD)(r - 2),
				 (WORD)(b - 3));
		} else {
			SetAPen(rp, fg);
			tbox((WORD)(x + 2), (WORD)(y + 2), (WORD)(r - 2),
			     (WORD)(b - 2));
			for (t = (WORD)(x + 3); t < r - 2; t = (WORD)(t + 2)) {
				Move(rp, t, (WORD)(y + 1));
				Draw(rp, t, (WORD)(y + 1));
				Move(rp, t, (WORD)(b - 1));
				Draw(rp, t, (WORD)(b - 1));
			}
		}
		break;
	case 6: { // CD/DVD: a disc with its hole (hires pixels are tall:
		  // 12 wide by one text line reads as a circle)
		WORD cx = (WORD)(x + 6), cy = (WORD)(y + h / 2);
		WORD ry = (WORD)((h - 1) / 2);
		SetAPen(rp, fg);
		DrawEllipse(rp, cx, cy, 5, ry);
		if (fill && ry > 2) {
			SetAPen(rp, PEN_ACCENT);
			DrawEllipse(rp, cx, cy, 3, (WORD)(ry - 2));
			SetAPen(rp, fg);
		}
		RectFill(rp, cx, cy, cx, cy);
		break;
	}
	case 7: // network or host drive: a drive on a cable
		if (fill) {
			SetAPen(rp, PEN_DARK);
			RectFill(rp, (WORD)(x + 1), y, (WORD)(r - 1), (WORD)(b - 3));
		}
		SetAPen(rp, fg);
		tbox((WORD)(x + 1), y, (WORD)(r - 1), (WORD)(b - 3));
		if (fill) // the drive's light, as on the hard disk
			SetAPen(rp, PEN_ACCENT);
		RectFill(rp, (WORD)(r - 4), (WORD)(b - 5), (WORD)(r - 3),
			 (WORD)(b - 5));
		SetAPen(rp, fg);
		Move(rp, (WORD)(x + 6), (WORD)(b - 2));
		Draw(rp, (WORD)(x + 6), b);
		Move(rp, x, b);
		Draw(rp, r, b);
		break;
	case 5: // archive: a parcel with a zip
		if (fill) {
			SetAPen(rp, PEN_ACCENT);
			RectFill(rp, (WORD)(x + 1), (WORD)(y + 1), (WORD)(r - 1),
				 (WORD)(b - 1));
		}
		SetAPen(rp, fg);
		tbox((WORD)(x + 1), y, (WORD)(r - 1), b);
		t = (WORD)(x + 6);
		Move(rp, t, y);
		Draw(rp, t, b);
		for (t = (WORD)(y + 2); t < b; t = (WORD)(t + 2)) {
			Move(rp, (WORD)(x + 5), t);
			Draw(rp, (WORD)(x + 7), t);
		}
		break;
	default: // drawer: cabinet with a handle
		if (fill) {
			SetAPen(rp, PEN_ACCENT);
			RectFill(rp, x, (WORD)(y + 1), r, b);
		}
		SetAPen(rp, fg);
		tbox(x, (WORD)(y + 1), r, b);
		Move(rp, (WORD)(x + 2), (WORD)(y + 3));
		Draw(rp, (WORD)(r - 2), (WORD)(y + 3));
		RectFill(rp, (WORD)(x + 4), (WORD)(y + 5), (WORD)(r - 4),
			 (WORD)(y + 5));
		break;
	}
}

// A node's label: "Name", "Work: (DH0:)", "!" after an unreadable one.
static int label_of(UWORD n, char *line) { // line: 80 bytes
	int len = 0;
	const char *s, *d;
	for (s = nodes[n].name; *s && len < 60; s++)
		line[len++] = *s;
	if (nodes[n].flags & TN_VOLUME)
		line[len++] = ':';
	if (nodes[n].dev[0]) {
		line[len++] = ' ';
		line[len++] = '(';
		for (d = nodes[n].dev; *d && len < 76; d++)
			line[len++] = *d;
		line[len++] = ':';
		line[len++] = ')';
	}
	if (nodes[n].flags & TN_ERROR)
		line[len++] = '!';
	line[len] = 0;
	return len;
}

static void draw_row(int row, UWORD n) {
	static char line[80];
	struct IntuiText t;
	WORD y = (WORD)(py + row * rh), ym = (WORD)(y + rh / 2);
	WORD yt = (WORD)(y + (rh - th) / 2); // text and icon, centred
	WORD xe = (WORD)(px + (nodes[n].depth - hcol) * fw); // hcol: scrolled
	WORD xi = (WORD)(xe + fw + 1), xt = (WORD)(xi + TICON_W + 4);
	int skip = 0; // label characters scrolled out on the left
	UBYTE fg = (UBYTE)(n == selected ? 0 : 1);
	UBYTE bg = (UBYTE)(n == selected ? 1 : 0);
	int cols, len = 0, kind;
	const char *s;

	if (xt < px && fw > 0) {
		skip = fm_divw(px - xt + fw - 1, fw);
		xt = (WORD)(xt + skip * fw);
	}
	cols = fw > 0 ? fm_divw(px + pw - xt, fw) : 0;
	SetAPen(rp, bg); // the whole row, then expander, icon, label
	RectFill(rp, px, y, (WORD)(px + pw - 1), (WORD)(y + rh - 1));
	if (xe + fw > px + pw)
		return;
	if (xe >= px && n != 0 && (!(nodes[n].flags & TN_LOADED)
				   || nodes[n].child != NONE)) // may have children
		draw_expander(xe, ym, (nodes[n].flags & TN_EXPANDED)
					  && nodes[n].child != NONE, fg);
	if (xi + TICON_W > px + pw)
		return;
	if (n == 0)
		kind = 0;
	else if (nodes[n].flags & TN_VOLUME) {
		int d = drive_of(n);
		kind = d == FM_DRIVE_FLOPPY ? 1
		       : d == FM_DRIVE_RAM  ? 3
		       : d == FM_DRIVE_CD   ? 6
		       : d == FM_DRIVE_NET  ? 7
					    : 2;
	} else if (nodes[n].flags & TN_ARCHIVE)
		kind = 5;
	else
		kind = 4;
	if (xi >= px)
		draw_ticon(xi, (WORD)(yt + 1), (WORD)(th - 2), kind, fg, n == selected);
	if (cols <= 0)
		return;
	len = label_of(n, line);
	if (skip >= len)
		return;
	s = line + skip; // the part left of the pane is scrolled out
	if (len - skip > cols)
		line[skip + cols] = 0;
	// (the hover box is drawn after the row, in row_paint)
	t.FrontPen = fg;
	t.BackPen = bg;
	t.DrawMode = JAM2;
	t.LeftEdge = 0;
	t.TopEdge = 0;
	t.ITextFont = 0;
	t.IText = (UBYTE *)s;
	t.NextText = 0;
	PrintIText(rp, &t, xt, yt);
}

// Draw one visible row: text, plus a box when it is the drag & drop
// hover target (task 4.5).
static void hover_box(int row, UBYTE pen) {
	WORD x0 = (WORD)(px + 1), y0 = (WORD)(py + row * rh);
	WORD x1 = (WORD)(px + pw - 2), y1 = (WORD)(y0 + rh - 1);
	SetAPen(rp, pen);
	Move(rp, x0, y0);
	Draw(rp, x1, y0);
	Draw(rp, x1, y1);
	Draw(rp, x0, y1);
	Draw(rp, x0, y0);
}

// Paint a row; with unbox set, first erase a hover box that was there
// (its bottom line and right edge lie outside the row text, so redrawing
// the text alone would leave them behind).
static void row_paint(int row, UWORD n, int unbox) {
	if (unbox)
		hover_box(row, 0);
	draw_row(row, n);
	if (n == hover)
		hover_box(row, 1);
}

// Widest expanded row against the width: maxcol, and hcol kept in range.
static void measure(void) {
	static char line[80];
	LONG widest = 0, w;
	int i;
	for (i = 0; i < nvisible; i++) {
		UWORD n = visible[i];
		w = (LONG)(nodes[n].depth + 1) * fw + 1 + TICON_W + 4
		    + (LONG)label_of(n, line) * fw;
		if (w > widest)
			widest = w;
	}
	maxcol = (WORD)(fw > 0 && widest > pw ? fm_divw(widest - pw + fw - 1, fw) : 0);
	if (hcol > maxcol)
		hcol = maxcol;
}

static void update_hscroll(void) {
	UWORD body = MAXBODY, pot = 0;
	if (!hsb_added || !twin)
		return;
	if (maxcol > 0) {
		WORD vis = (WORD)(fw > 0 ? fm_divw(pw, fw) : 1);
		body = (UWORD)(((ULONG)vis * MAXBODY) / (ULONG)(vis + maxcol));
		pot = (UWORD)(((ULONG)hcol * MAXPOT) / (ULONG)maxcol);
	}
	if (hpi.HorizBody != body || hpi.HorizPot != pot)
		ModifyProp(&hsb, twin, 0, AUTOKNOB | FREEHORIZ, pot, 0, body,
			   MAXBODY);
}

void fm_tree_draw(void) {
	int fit = rows_fit(), i;

	if (!rp || fit <= 0)
		return;
	flatten();
	measure();
	update_hscroll();
	scroll_to_selected();
	for (i = 0; i < fit && top_row + i < nvisible; i++)
		row_paint(i, visible[top_row + i], 0);
	if (i < fit) { // clear below the last row
		SetAPen(rp, 0);
		RectFill(rp, px, (WORD)(py + i * rh), (WORD)(px + pw - 1),
			 (WORD)(py + ph - 1));
	}
}

// ---- input ------------------------------------------------------------------

static void expand(UWORD n) {
	if (n == 0 || (nodes[n].flags & TN_EXPANDED))
		return;
	last_err = 0;
	if (!(nodes[n].flags & TN_LOADED) || (nodes[n].flags & TN_ERROR))
		if (load_children(n) != 0)
			return;
	nodes[n].flags |= TN_EXPANDED;
}

static void collapse(UWORD n) {
	if (n != 0)
		nodes[n].flags &= ~TN_EXPANDED;
}

static void toggle(UWORD n) {
	if (nodes[n].flags & TN_EXPANDED)
		collapse(n);
	else
		expand(n);
}

static int select_node(UWORD n) {
	if (n == selected)
		return 0;
	selected = n;
	return 1;
}

// Drop-target hit test for drag & drop: the node under (x, y) when it is a
// valid target (not the computer root, not on the +/- column), else NONE.
// Pure hit test - it does NOT select the node (the drag decides later).
UWORD fm_tree_hit(WORD x, WORD y) {
	UWORD n;
	int row, col;

	if (x < px || x >= px + pw || y < py || y >= py + ph || rh <= 0)
		return (UWORD)NONE;
	flatten();
	row = top_row + fm_divw(y - py, rh);
	if (row >= nvisible)
		return (UWORD)NONE;
	n = visible[row];
	col = fw > 0 ? fm_divw(x - px, fw) + hcol : 0;
	if (n == 0 || col == nodes[n].depth)
		return (UWORD)NONE;
	return n;
}

// Box the node under the pointer during a drag (fm_ui drives this from
// MOUSEMOVE/SELECTUP). Only the rows whose hover state changed repaint.
void fm_tree_hover(UWORD node) {
	UWORD old = hover;
	int new_row;

	if (node == old)
		return;
	hover = node;
	new_row = node != FM_TREE_NO_NODE ? row_of(node) : -1;
	if (!rp)
		return;
	flatten(); // the list may have scrolled since the last event
	if (old != FM_TREE_NO_NODE) {
		int r = row_of(old);
		if (r >= (int)top_row && r < (int)top_row + rows_fit())
			row_paint(r - top_row, old, 1);
	}
	if (new_row >= (int)top_row && new_row < (int)top_row + rows_fit())
		row_paint(new_row - top_row, node, 0);
}

static int drag_scroll_tick; // events since the last auto-scroll step

int fm_tree_drag_scroll(WORD y) {
	int fit = rows_fit();

	drag_scroll_tick++;
	if (!fit || y < py || y >= py + ph || drag_scroll_tick % 4)
		return 0;
	if (y < (WORD)(py + fit * rh / 3)) { // top edge: scroll up
		if (top_row == 0)
			return 0;
		top_row--;
	} else if (y >= (WORD)(py + ph - fit * rh / 3)) { // bottom: scroll down
		if ((UWORD)top_row + (UWORD)fit >= nvisible)
			return 0;
		top_row++;
	} else
		return 0;
	fm_tree_draw();
	return 1;
}

// Any node under (x, y), the root included (right-click menu), or NONE.
UWORD fm_tree_node_at(WORD x, WORD y) {
	int row;

	if (x < px || x >= px + pw || y < py || y >= py + ph || rh <= 0)
		return (UWORD)NONE;
	flatten();
	row = top_row + fm_divw(y - py, rh);
	return row < nvisible ? visible[row] : (UWORD)NONE;
}

void fm_tree_set_root_name(const char *name) {
	int i;
	for (i = 0; i < FM_MAX_NAME - 1 && name[i]; i++)
		nodes[0].name[i] = name[i];
	nodes[0].name[i] = 0;
}

int fm_tree_click(WORD x, WORD y) {
	int row, col;
	UWORD n;

	if (x < px || x >= px + pw || y < py || y >= py + ph || rh <= 0)
		return 0;
	flatten();
	row = top_row + fm_divw(y - py, rh);
	if (row >= nvisible)
		return 0;
	n = visible[row];
	col = fw > 0 ? fm_divw(x - px, fw) + hcol : 0;
	if (col == nodes[n].depth) { // the +/- column
		toggle(n);
		return select_node(n) | 1; // redraw either way
	}
	return select_node(n);
}

#define RAW_RETURN 0x44
#define RAW_UP     0x4C
#define RAW_DOWN   0x4D
#define RAW_RIGHT  0x4E
#define RAW_LEFT   0x4F

int fm_tree_key(UWORD code) {
	int r;

	flatten();
	r = row_of(selected);
	switch (code) {
	case RAW_UP:
		return r > 0 ? select_node(visible[r - 1]) : 0;
	case RAW_DOWN:
		return r + 1 < nvisible ? select_node(visible[r + 1]) : 0;
	case RAW_RIGHT:
		if (!(nodes[selected].flags & TN_EXPANDED)) {
			expand(selected);
			return 1;
		}
		if (nodes[selected].child != NONE)
			return select_node(nodes[selected].child);
		return 0;
	case RAW_LEFT:
		if ((nodes[selected].flags & TN_EXPANDED) && selected != 0) {
			collapse(selected);
			return 1;
		}
		return selected != 0 ? select_node(nodes[selected].parent) : 0;
	case RAW_RETURN:
		toggle(selected);
		return 1;
	}
	return 0;
}

int fm_tree_gadget(ULONG cls, APTR address) {
	WORD c;
	if (!hsb_added)
		return 0;
	if (cls == IDCMP_GADGETDOWN || cls == IDCMP_GADGETUP) {
		if (address != (APTR)&hsb)
			return 0;
		hsb_held = cls == IDCMP_GADGETDOWN;
	} else if (!(cls == IDCMP_MOUSEMOVE && hsb_held)) {
		return 0;
	}
	c = (WORD)(maxcol ? ((ULONG)hpi.HorizPot * maxcol + MAXPOT / 2) / MAXPOT
		   : 0);
	if (c != hcol) {
		hcol = c;
		fm_tree_draw();
	}
	return 1;
}

void fm_tree_detach(void) {
	if (hsb_added && twin)
		RemoveGadget(twin, &hsb);
	hsb_added = 0;
	twin = 0;
}
