// fm_progress - progress dialog for batch operations (task 4.1).
// See fm_progress.h. KS1.3 Intuition only: a plain window, a boolean
// gadget with a Border, IntuiText and RectFill bars.
#include "support/gcc8_c_support.h"
#include "fm_str.h"
#include "fm_sys.h"
#include "fm_progress.h"
#include "fm_size.h"

#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <graphics/gfxbase.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <inline/exec.h>

extern struct ExecBase *SysBase;
extern struct GfxBase *GfxBase;
extern struct IntuitionBase *IntuitionBase;

#define COLS 40            // text width of the dialog in characters
#define RAWKEY_ESC 0x45
#define PEN_BG 0
#define PEN_TEXT 1
#define PEN_FILL 3         // orange on 4 colours; falls back to 1 on 2

static struct Window *dlg;
static struct Window *parent_win;   // re-activated when dlg closes
static int cancelled;
static WORD fw = 8, rh = 10;          // font metrics
static WORD tx, bar_w, y_item, y_bar1, y_count, y_bar2;
static WORD fill1, fill2;             // filled widths already drawn
static ULONG total_items, total_bytes;
static ULONG last_items_done = (ULONG)-1;

static struct Gadget cancel_gad;
static struct IntuiText cancel_text;
static struct Border cancel_border;
static WORD cancel_xy[10];

int fm_progress_cancelled(void) {
	return cancelled;
}

static UBYTE fill_pen(void) {
	return (UBYTE)(dlg->RPort->BitMap->Depth >= 2 ? PEN_FILL : PEN_TEXT);
}

static void text_at(WORD y, const char *s) {
	fm_text(dlg->RPort, tx, y, s, COLS, PEN_TEXT, PEN_BG);
}

static void bar_frame(WORD y) {
	struct RastPort *rp = dlg->RPort;
	SetAPen(rp, PEN_TEXT);
	Move(rp, (WORD)(tx - 1), (WORD)(y - 1));
	Draw(rp, (WORD)(tx + bar_w), (WORD)(y - 1));
	Draw(rp, (WORD)(tx + bar_w), (WORD)(y + rh - 2));
	Draw(rp, (WORD)(tx - 1), (WORD)(y + rh - 2));
	Draw(rp, (WORD)(tx - 1), (WORD)(y - 1));
}

// Grow (or reset) a bar to `want` pixels, painting only the difference.
static void bar_set(WORD y, WORD *have, WORD want) {
	struct RastPort *rp = dlg->RPort;
	if (want > bar_w)
		want = bar_w;
	if (want < *have) { // new item: clear back to the new width
		SetAPen(rp, PEN_BG);
		RectFill(rp, (WORD)(tx + want), y, (WORD)(tx + *have - 1),
			 (WORD)(y + rh - 3));
	} else if (want > *have) {
		SetAPen(rp, fill_pen());
		RectFill(rp, (WORD)(tx + *have), y, (WORD)(tx + want - 1),
			 (WORD)(y + rh - 3));
	}
	*have = want;
}

// done/total scaled to bar_w without overflowing 32 bits.
static WORD scale(ULONG done, ULONG total) {
	if (!total)
		return 0;
	if (done >= total)
		return bar_w;
	while (total > 0x00FFFFFFUL) { // keep done * bar_w within a ULONG
		total >>= 4;
		done >>= 4;
	}
	return (WORD)((done * (ULONG)bar_w) / (total ? total : 1));
}



// Into the COLS-character count line (b holds COLS + 1).
#define put(b, n, s) fm_append(b, n, COLS + 1, s)
#define put_num(b, n, v) fm_append_num(b, n, COLS + 1, (LONG)(v))

// Check the dialog's port for Cancel / Esc without blocking.
static void poll_cancel(void) {
	struct IntuiMessage *m;
	while ((m = (struct IntuiMessage *)GetMsg(dlg->UserPort))) {
		ULONG cls = m->Class;
		UWORD code = m->Code;
		APTR addr = m->IAddress;
		ReplyMsg((struct Message *)m);
		if ((cls == IDCMP_GADGETUP && addr == (APTR)&cancel_gad)
			|| (cls == IDCMP_RAWKEY && code == RAWKEY_ESC))
			cancelled = 1;
	}
}

static int update(struct fm_progress *p) {
	fm_sys_sample(); // task 7.3: chip low-water mark during operations
	char b[COLS + 1];
	int n;

	if (!dlg)
		return 0;
	// fm_ops reuses one path buffer, so detect a new item by its start
	// (bytes_done == 0) or by the item count moving on, not the pointer.
	if (p->item && (p->bytes_done == 0 || p->items_done != last_items_done)) {
		// Show the tail of long paths: the file name matters most.
		const char *s = p->item;
		int len = (int)strlen(s);
		if (len > COLS)
			s += len - COLS;
		text_at(y_item, s);
		last_items_done = p->items_done;
	}
	bar_set(y_bar1, &fill1, scale(p->bytes_done, p->bytes_total));
	n = put_num(b, 0, p->items_done);
	if (total_items) {
		n = put(b, n, " of ");
		n = put_num(b, n, total_items);
	}
	n = put(b, n, " items");
	if (total_bytes) {
		n = put(b, n, ", ");
		n = fm_size_bytes(b, n, COLS + 1, p->bytes_all, 1);
		n = put(b, n, " of ");
		n = fm_size_bytes(b, n, COLS + 1, total_bytes, 1);
	}
	b[n] = 0;
	text_at(y_count, b);
	bar_set(y_bar2, &fill2, total_bytes ? scale(p->bytes_all, total_bytes)
					: scale(p->items_done, total_items));
	poll_cancel();
	return cancelled;
}

int fm_progress_counting(struct fm_progress *pr, ULONG items, ULONG bytes) {
	char b[COLS + 1];
	int n;

	(void)pr;
	if (!dlg)
		return 0;
	n = put(b, 0, "Counting: ");
	n = put_num(b, n, items);
	n = put(b, n, items == 1 ? " item" : " items");
	if (bytes) {
		n = put(b, n, ", ");
		n = fm_size_bytes(b, n, COLS + 1, bytes, 1);
	}
	b[n] = 0;
	text_at(y_count, b);
	poll_cancel();
	return cancelled;
}

void fm_progress_totals(struct fm_progress *pr, ULONG items, ULONG bytes) {
	pr->items_total = total_items = items;
	total_bytes = bytes;
}

int fm_progress_begin(struct fm_progress *pr, struct Window *parent,
		      const char *title,
		      ULONG items_total, ULONG bytes_total) {
	struct NewWindow nw;
	struct Screen wb;
	WORD w, h, bw, bh;

	memset(pr, 0, sizeof(*pr));
	pr->op = title;
	parent_win = parent;
	pr->items_total = items_total;
	pr->update = update;
	cancelled = 0;
	total_items = items_total;
	total_bytes = bytes_total;
	last_items_done = (ULONG)-1;
	fill1 = fill2 = 0;
	if (GfxBase && GfxBase->DefaultFont) {
		fw = (WORD)GfxBase->DefaultFont->tf_XSize;
		rh = (WORD)(GfxBase->DefaultFont->tf_YSize + 2);
	}
	memset(&wb, 0, sizeof(wb));
	if (!GetScreenData((APTR)&wb, sizeof(wb), WBENCHSCREEN, 0)) {
		wb.Width = 640;
		wb.Height = 200;
	}

	// Layout inside the borders (window border sizes are known only after
	// opening, so leave room for the KS1.3 defaults: ~11 top, 4 sides).
	tx = 12;
	bar_w = (WORD)(COLS * fw);
	y_item = 16;
	y_bar1 = (WORD)(y_item + rh + 2);
	y_count = (WORD)(y_bar1 + rh + 4);
	y_bar2 = (WORD)(y_count + rh + 2);
	bw = (WORD)(10 * fw);
	bh = (WORD)(rh + 4);
	w = (WORD)(bar_w + 2 * tx);
	h = (WORD)(y_bar2 + rh + 8 + bh + 8);

	// Cancel: boolean gadget with a box border and centred text.
	cancel_xy[0] = 0;          cancel_xy[1] = 0;
	cancel_xy[2] = (WORD)(bw - 1); cancel_xy[3] = 0;
	cancel_xy[4] = (WORD)(bw - 1); cancel_xy[5] = (WORD)(bh - 1);
	cancel_xy[6] = 0;          cancel_xy[7] = (WORD)(bh - 1);
	cancel_xy[8] = 0;          cancel_xy[9] = 0;
	memset(&cancel_border, 0, sizeof(cancel_border));
	cancel_border.FrontPen = PEN_TEXT;
	cancel_border.DrawMode = JAM1;
	cancel_border.Count = 5;
	cancel_border.XY = cancel_xy;
	memset(&cancel_text, 0, sizeof(cancel_text));
	cancel_text.FrontPen = PEN_TEXT;
	cancel_text.DrawMode = JAM1;
	cancel_text.LeftEdge = (WORD)((bw - 6 * fw) / 2);
	cancel_text.TopEdge = 2;
	cancel_text.IText = (UBYTE *)"Cancel";
	memset(&cancel_gad, 0, sizeof(cancel_gad));
	cancel_gad.LeftEdge = (WORD)((w - bw) / 2);
	cancel_gad.TopEdge = (WORD)(h - bh - 6);
	cancel_gad.Width = bw;
	cancel_gad.Height = bh;
	cancel_gad.Flags = GFLG_GADGHCOMP;
	cancel_gad.Activation = GACT_RELVERIFY;
	cancel_gad.GadgetType = GTYP_BOOLGADGET;
	cancel_gad.GadgetRender = (APTR)&cancel_border;
	cancel_gad.GadgetText = &cancel_text;

	memset(&nw, 0, sizeof(nw));
	nw.Width = w;
	nw.Height = h;
	nw.LeftEdge = (WORD)((wb.Width - w) / 2);
	nw.TopEdge = (WORD)((wb.Height - h) / 2);
	nw.DetailPen = (UBYTE)-1;
	nw.BlockPen = (UBYTE)-1;
	nw.IDCMPFlags = IDCMP_GADGETUP | IDCMP_RAWKEY;
	nw.Flags = WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_ACTIVATE
		   | WFLG_SMART_REFRESH | WFLG_NOCAREREFRESH;
	nw.FirstGadget = &cancel_gad;
	nw.Title = (UBYTE *)title;
	nw.Type = WBENCHSCREEN;
	dlg = OpenWindow(&nw);
	if (!dlg)
		return 0;
	bar_frame(y_bar1);
	bar_frame(y_bar2);
	pr->user = dlg;
	return 1;
}

void fm_progress_end(struct fm_progress *pr) {
	if (dlg) {
		struct IntuiMessage *m;
		while ((m = (struct IntuiMessage *)GetMsg(dlg->UserPort)))
			ReplyMsg((struct Message *)m);
		// KS1.3 leaves no window active after the active one closes:
		// hand the keyboard back unless the user clicked elsewhere.
		int was_active = (IntuitionBase->ActiveWindow == dlg);
		CloseWindow(dlg);
		dlg = 0;
		if (was_active && parent_win)
			ActivateWindow(parent_win);
	}
	if (pr)
		pr->update = 0;
}
