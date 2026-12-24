// fm_dialog - modal dialogs for commands (task 4.2). See fm_dialog.h.
#include "support/gcc8_c_support.h"
#include "fm_str.h"
#define text_at fm_text
#define lower fm_lower
#define name_cmp fm_name_cmp
#include "fm_sys.h"
#include "fm_dialog.h"
#include "fm_provider.h"
#include "fm_ops.h"

#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/sghooks.h>
#include <utility/hooks.h>
#include <graphics/gfxbase.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <exec/memory.h>
#include <inline/exec.h>

extern struct ExecBase *SysBase;
extern struct GfxBase *GfxBase;
extern struct IntuitionBase *IntuitionBase;

#define PEN_BG 0
#define PEN_TEXT 1
#define RAW_RETURN 0x44
#define RAW_ESC 0x45
#define RAW_UP 0x4C
#define RAW_DOWN 0x4D
#define POPUP_MAX 32   // rows in a popup menu
#define POPUP_SEP_H 5  // height of a separator row

static WORD fw = 8, rh = 10;

static void font_metrics(void) {
	if (GfxBase && GfxBase->DefaultFont) {
		fw = (WORD)GfxBase->DefaultFont->tf_XSize;
		rh = (WORD)(GfxBase->DefaultFont->tf_YSize + 2);
	}
}


// Close a dialog and give the keyboard back to its parent. KS1.3 leaves
// NO window active when the active window closes, so keys would go
// nowhere until the user clicked. Only when the dialog was still active:
// if the user clicked into another window, that one keeps the focus.
static void close_dialog(struct Window *w, struct Window *parent) {
	int was_active = (IntuitionBase->ActiveWindow == w);
	CloseWindow(w);
	if (was_active && parent)
		ActivateWindow(parent);
}

static void drain(struct Window *w) {
	struct IntuiMessage *m;
	while ((m = (struct IntuiMessage *)GetMsg(w->UserPort)))
		ReplyMsg((struct Message *)m);
}

static void centre_on_screen(struct NewWindow *nw) {
	struct Screen wb;
	memset(&wb, 0, sizeof(wb));
	if (!GetScreenData((APTR)&wb, sizeof(wb), WBENCHSCREEN, 0)) {
		wb.Width = 640;
		wb.Height = 200;
	}
	nw->LeftEdge = (WORD)((wb.Width - nw->Width) / 2);
	nw->TopEdge = (WORD)((wb.Height - nw->Height) / 2);
}

// ---- boolean button with a box border ---------------------------------------

struct button {
	struct Gadget g;
	struct Border b;
	struct IntuiText t;
	WORD xy[10];
};

static void make_button(struct button *bt, WORD x, WORD y, WORD w, WORD h,
			const char *label, UWORD id) {
	memset(bt, 0, sizeof(*bt));
	bt->xy[2] = (WORD)(w - 1);
	bt->xy[4] = (WORD)(w - 1);
	bt->xy[5] = (WORD)(h - 1);
	bt->xy[7] = (WORD)(h - 1);
	bt->b.FrontPen = PEN_TEXT;
	bt->b.DrawMode = JAM1;
	bt->b.Count = 5;
	bt->b.XY = bt->xy;
	bt->t.FrontPen = PEN_TEXT;
	bt->t.DrawMode = JAM1;
	bt->t.LeftEdge = (WORD)((w - (WORD)strlen(label) * fw) / 2);
	bt->t.TopEdge = 2;
	bt->t.IText = (UBYTE *)label;
	bt->g.LeftEdge = x;
	bt->g.TopEdge = y;
	bt->g.Width = w;
	bt->g.Height = h;
	bt->g.Flags = GFLG_GADGHCOMP;
	bt->g.Activation = GACT_RELVERIFY;
	bt->g.GadgetType = GTYP_BOOLGADGET;
	bt->g.GadgetRender = (APTR)&bt->b;
	bt->g.GadgetText = &bt->t;
	bt->g.GadgetID = id;
}

// ---- name prompt ------------------------------------------------------------

#define ASK_COLS 32
#define ID_STR 1
#define ID_OK 2
#define ID_CANCEL 3
#define ESC_CODE 0x1B

// Esc in an active string gadget. From 2.0 on, Intuition hands every key
// to the active string gadget and none reach IDCMP_RAWKEY, so Esc could not
// cancel the prompt. An edit hook (V37+) ends the gadget on Esc with Code
// ESC_CODE, which the dialog loop reads as Cancel. KS1.3 has no hooks and
// types Esc into the buffer as character 0x1B instead: the loop looks for
// it on every INTUITICKS (~10/s while the dialog is active) and at the end.
// Intuition calls hooks with a0 = hook, a2 = SGWork, a1 = message; the
// stub below passes them to C on the stack.
__attribute__((used)) ULONG fm_esc_hook_c(struct Hook *h, struct SGWork *sgw,
					  ULONG *msg) {
	(void)h;
	if (*msg != SGH_KEY)
		return 0;
	if (sgw->IEvent->ie_Code == RAW_ESC) { // key down only
		sgw->Actions = (sgw->Actions & ~(SGA_USE | SGA_BEEP)) | SGA_END;
		sgw->Code = ESC_CODE;
	}
	return 1;
}
ULONG fm_esc_hook_entry(void);
__asm__(
	"	.text\n"
	"	.even\n"
	"	.globl fm_esc_hook_entry\n"
	"fm_esc_hook_entry:\n"
	"	move.l %a1,-(%sp)\n"
	"	move.l %a2,-(%sp)\n"
	"	move.l %a0,-(%sp)\n"
	"	jsr fm_esc_hook_c\n"
	"	lea 12(%sp),%sp\n"
	"	rts\n");

int fm_ask_string(struct Window *parent, const char *title,
		  const char *prompt, char *buf, int max) {
	static UBYTE sbuf[ASK_COLS + 2], undo[ASK_COLS + 2], work[ASK_COLS + 2];
	static struct StringInfo si;
	static struct StringExtend sx_ext;
	static struct Hook esc_hook;
	static struct Gadget sg;
	static struct Border sborder;
	static WORD sxy[10];
	static struct button ok, cancel;
	struct NewWindow nw;
	struct Window *w;
	WORD bw, bh, sx, sy, sw;
	int result = -1, i;

	font_metrics();
	if (max > (int)sizeof(sbuf))
		max = sizeof(sbuf);
	for (i = 0; i < max - 1 && buf[i]; i++)
		sbuf[i] = (UBYTE)buf[i];
	sbuf[i] = 0;

	sx = 14;
	sy = (WORD)(14 + rh + 6);
	sw = (WORD)(ASK_COLS * fw);
	bw = (WORD)(10 * fw);
	bh = (WORD)(rh + 4);

	memset(&si, 0, sizeof(si));
	si.Buffer = sbuf;
	si.UndoBuffer = undo;
	si.MaxChars = (WORD)max;
	si.BufferPos = (WORD)i;
	// Container frame drawn as the gadget's border, just outside the text.
	sxy[0] = -3;            sxy[1] = -2;
	sxy[2] = (WORD)(sw + 2); sxy[3] = -2;
	sxy[4] = (WORD)(sw + 2); sxy[5] = (WORD)(rh);
	sxy[6] = -3;            sxy[7] = (WORD)(rh);
	sxy[8] = -3;            sxy[9] = -2;
	memset(&sborder, 0, sizeof(sborder));
	sborder.FrontPen = PEN_TEXT;
	sborder.DrawMode = JAM1;
	sborder.Count = 5;
	sborder.XY = sxy;
	memset(&sg, 0, sizeof(sg));
	sg.LeftEdge = sx;
	sg.TopEdge = sy;
	sg.Width = sw;
	sg.Height = (WORD)(rh - 1);
	sg.Flags = GFLG_GADGHCOMP;
	sg.Activation = GACT_RELVERIFY;
	sg.GadgetType = GTYP_STRGADGET;
	sg.GadgetRender = (APTR)&sborder;
	sg.SpecialInfo = (APTR)&si;
	sg.GadgetID = ID_STR;
	if (IntuitionBase->LibNode.lib_Version >= 37 && GfxBase
	    && GfxBase->DefaultFont) {
		// 1.3's StringInfo has a private LayerPtr where Extension is.
		memset(&sx_ext, 0, sizeof(sx_ext));
		memset(&esc_hook, 0, sizeof(esc_hook));
		esc_hook.h_Entry = (HOOKFUNC)fm_esc_hook_entry;
		sx_ext.Font = GfxBase->DefaultFont;
		sx_ext.Pens[0] = sx_ext.ActivePens[0] = PEN_TEXT;
		sx_ext.Pens[1] = sx_ext.ActivePens[1] = PEN_BG;
		sx_ext.EditHook = &esc_hook;
		sx_ext.WorkBuffer = work;
		si.Extension = &sx_ext;
		sg.Flags |= GFLG_STRINGEXTEND;
	}

	memset(&nw, 0, sizeof(nw));
	nw.Width = (WORD)(sw + 2 * sx);
	nw.Height = (WORD)(sy + rh + 10 + bh + 8);
	make_button(&ok, 14, (WORD)(nw.Height - bh - 6), bw, bh, "OK", ID_OK);
	make_button(&cancel, (WORD)(nw.Width - bw - 14),
		    (WORD)(nw.Height - bh - 6), bw, bh, "Cancel", ID_CANCEL);
	sg.NextGadget = &ok.g;
	ok.g.NextGadget = &cancel.g;
	centre_on_screen(&nw);
	nw.DetailPen = (UBYTE)-1;
	nw.BlockPen = (UBYTE)-1;
	nw.IDCMPFlags = IDCMP_GADGETUP | IDCMP_RAWKEY | IDCMP_INTUITICKS;
	nw.Flags = WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_ACTIVATE
		   | WFLG_SMART_REFRESH | WFLG_NOCAREREFRESH | WFLG_RMBTRAP;
	nw.FirstGadget = &sg;
	nw.Title = (UBYTE *)title;
	nw.Type = WBENCHSCREEN;
	w = OpenWindow(&nw);
	fm_sys_sample(); // task 7.3: chip with the dialog open
	if (!w)
		return 0;
	text_at(w->RPort, sx, 14, prompt, ASK_COLS, PEN_TEXT, PEN_BG);
	ActivateGadget(&sg, w, 0); // type straight away

	while (result < 0) {
		struct IntuiMessage *m;
		WaitPort(w->UserPort);
		while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
			ULONG cls = m->Class;
			UWORD code = m->Code;
			struct Gadget *g = (struct Gadget *)m->IAddress;
			ReplyMsg((struct Message *)m);
			if (cls == IDCMP_GADGETUP && result < 0)
				result = (g->GadgetID == ID_CANCEL
					  || (g->GadgetID == ID_STR
					      && code == ESC_CODE)) ? 0 : 1;
			else if (cls == IDCMP_RAWKEY && code == RAW_ESC)
				result = 0;
			else if (cls == IDCMP_RAWKEY && code == RAW_RETURN)
				result = 1;
			if (result != 0) // Esc typed into the field (KS1.3)
				for (i = 0; sbuf[i]; i++)
					if (sbuf[i] == ESC_CODE)
						result = 0;
		}
	}
	drain(w);
	close_dialog(w, parent);
	if (result && sbuf[0]) {
		for (i = 0; i < max - 1 && sbuf[i]; i++)
			buf[i] = (char)sbuf[i];
		buf[i] = 0;
		return 1;
	}
	return 0;
}

// ---- yes/no -------------------------------------------------------------------

int fm_confirm(struct Window *parent, const char *line1, const char *line2,
	       const char *yes, const char *no) {
	struct IntuiText body2 = { 0, 1, JAM2, 6, 14, 0, (UBYTE *)line2, 0 };
	struct IntuiText body = { 0, 1, JAM2, 6, 4, 0, (UBYTE *)line1, 0 };
	struct IntuiText pos = { 0, 1, JAM2, 6, 3, 0, (UBYTE *)yes, 0 };
	struct IntuiText neg = { 0, 1, JAM2, 6, 3, 0, (UBYTE *)no, 0 };
	int len1 = (int)strlen(line1), len2 = line2 ? (int)strlen(line2) : 0;
	WORD width;

	font_metrics();
	body2.TopEdge = (WORD)(4 + rh);
	if (line2)
		body.NextText = &body2;
	width = (WORD)(((len1 > len2 ? len1 : len2) + 6) * fw);
	if (width < 30 * fw)
		width = (WORD)(30 * fw);
	return AutoRequest(parent, &body, &pos, &neg, 0, 0, width,
			   (WORD)(rh * 5 + 20)) ? 1 : 0;
}

// ---- popup menu -----------------------------------------------------------------

int fm_popup(struct Window *parent, WORD x, WORD y,
	     const char *const items[], const UBYTE enabled[], int n) {
	struct NewWindow nw;
	struct Screen wb;
	struct Window *w;
	int i, cols = 0, cur = -1, result = -2;
	WORD iw, ytop[POPUP_MAX + 1];
	ULONG t0s, t0m;

	font_metrics();
	if (n > POPUP_MAX)
		n = POPUP_MAX;
	// Rows: items are a text line high, separators (NULL) a thin gap.
	ytop[0] = 2;
	for (i = 0; i < n; i++) {
		ytop[i + 1] = (WORD)(ytop[i] + (items[i] ? rh : POPUP_SEP_H));
		if (items[i] && (int)strlen(items[i]) > cols)
			cols = (int)strlen(items[i]);
	}
	iw = (WORD)((cols + 2) * fw);
	memset(&wb, 0, sizeof(wb));
	if (!GetScreenData((APTR)&wb, sizeof(wb), WBENCHSCREEN, 0)) {
		wb.Width = 640;
		wb.Height = 200;
	}
	memset(&nw, 0, sizeof(nw));
	nw.Width = (WORD)(iw + 4);
	nw.Height = (WORD)(ytop[n] + 2);
	// Open just right of and below the pointer, so releasing the button
	// where it was pressed picks nothing (Workbench-like hold-and-drag).
	nw.LeftEdge = (WORD)(x + 6);
	nw.TopEdge = (WORD)(y + 4);
	if (nw.LeftEdge + nw.Width > wb.Width)
		nw.LeftEdge = (WORD)(wb.Width - nw.Width);
	if (nw.TopEdge + nw.Height > wb.Height)
		nw.TopEdge = (WORD)(wb.Height - nw.Height);
	nw.DetailPen = (UBYTE)-1;
	nw.BlockPen = (UBYTE)-1;
	nw.IDCMPFlags = IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_RAWKEY
			| IDCMP_INACTIVEWINDOW;
	nw.Flags = WFLG_BORDERLESS | WFLG_ACTIVATE | WFLG_RMBTRAP
		   | WFLG_REPORTMOUSE | WFLG_SMART_REFRESH | WFLG_NOCAREREFRESH;
	nw.Type = WBENCHSCREEN;
	w = OpenWindow(&nw);
	fm_sys_sample(); // task 7.3: chip with the dialog open
	if (!w)
		return -1;
	CurrentTime(&t0s, &t0m); // parent input after this cancels the popup
	// Frame, then the items (ghosted ones in the background colour's
	// complement are not available on 2 colours, so mark them with dots).
	SetAPen(w->RPort, PEN_TEXT);
	RectFill(w->RPort, 0, 0, (WORD)(nw.Width - 1), (WORD)(nw.Height - 1));

#define DRAW_ITEM(k, hi)                                                     \
	do {                                                                 \
		char lab[40];                                                \
		int q = 0;                                                   \
		const char *s = items[k];                                    \
		if (!s) { /* separator: a line across the gap */             \
			SetAPen(w->RPort, PEN_BG);                           \
			Move(w->RPort, 4, (WORD)(ytop[k] + POPUP_SEP_H / 2)); \
			Draw(w->RPort, (WORD)(nw.Width - 5),                 \
			     (WORD)(ytop[k] + POPUP_SEP_H / 2));              \
			break;                                               \
		}                                                            \
		lab[q++] = ' ';                                              \
		while (*s && q < 38)                                         \
			lab[q++] = enabled[k] ? *s++ : (s++, '.');           \
		lab[q] = 0;                                                  \
		text_at(w->RPort, 2, ytop[k], lab, cols + 2,                 \
			(hi) ? PEN_TEXT : PEN_BG, (hi) ? PEN_BG : PEN_TEXT);  \
	} while (0)

	for (i = 0; i < n; i++)
		DRAW_ITEM(i, 0);

	while (result == -2) {
		struct IntuiMessage *m;
		ULONG psig = parent ? 1UL << parent->UserPort->mp_SigBit : 0;
		Wait((1UL << w->UserPort->mp_SigBit) | psig);
		// If a key or click reaches the parent instead, this popup never
		// got the focus: cancel rather than leave the program waiting.
		// (The message stays queued for the parent's own loop.)
		if (parent) {
			struct IntuiMessage *pm = (struct IntuiMessage *)
				parent->UserPort->mp_MsgList.lh_Head;
			struct IntuiMessage *next;
			for (; (next = (struct IntuiMessage *)
				    pm->ExecMessage.mn_Node.ln_Succ) != 0;
			     pm = next) {
				// A MENUVERIFY that slipped in before the parent
				// turned it off: Intuition waits for this reply,
				// system wide - answer it now.
				if (pm->Class == IDCMP_MENUVERIFY) {
					Forbid();
					Remove(&pm->ExecMessage.mn_Node);
					Permit();
					ReplyMsg((struct Message *)pm);
					continue;
				}
				// Only fresh key presses / left clicks: the right
				// button that opened us may also arrive there.
				int fresh = pm->Seconds > t0s
					    || (pm->Seconds == t0s
						&& pm->Micros > t0m);
				if (fresh && ((pm->Class == IDCMP_RAWKEY
					       && pm->Code < 0x80)
					      || (pm->Class == IDCMP_MOUSEBUTTONS
						  && pm->Code == SELECTDOWN)))
					result = -1;
			}
		}
		while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
			ULONG cls = m->Class;
			UWORD code = m->Code;
			WORD mx = m->MouseX, my = m->MouseY;
			int at = -1;
			ReplyMsg((struct Message *)m);
			if (mx >= 0 && mx < nw.Width && my >= 2
				&& my < ytop[n])
				for (at = 0; my >= ytop[at + 1]; at++)
					;
			if (at >= 0 && !enabled[at])
				at = -1;
			switch (cls) {
			case IDCMP_MOUSEMOVE:
				if (at != cur) {
					if (cur >= 0)
						DRAW_ITEM(cur, 0);
					if (at >= 0)
						DRAW_ITEM(at, 1);
					cur = at;
				}
				break;
			case IDCMP_MOUSEBUTTONS:
				if (code == SELECTUP || code == MENUUP) {
					if (at >= 0)
						result = at;
					// release outside: stay open
				} else if (code == SELECTDOWN && at < 0
					   && (mx < 0 || my < 0
					       || mx >= nw.Width
					       || my >= nw.Height)) {
					result = -1; // click elsewhere
				}
				break;
			case IDCMP_RAWKEY:
				if (code == RAW_ESC)
					result = -1;
				else if (code == RAW_RETURN && cur >= 0)
					result = cur;
				else if (code == RAW_UP || code == RAW_DOWN) {
					int nx = cur, step = code == RAW_UP
							     ? -1 : 1, k;
					for (k = 0; k < n; k++) {
						nx += step;
						if (nx < 0)
							nx = n - 1;
						if (nx >= n)
							nx = 0;
						if (enabled[nx])
							break;
					}
					if (cur >= 0)
						DRAW_ITEM(cur, 0);
					cur = nx;
					DRAW_ITEM(cur, 1);
				}
				break;
			case IDCMP_INACTIVEWINDOW:
				result = -1; // clicked into another window
				break;
			}
		}
	}
#undef DRAW_ITEM
	drain(w);
	close_dialog(w, parent);
	return result;
}

// ---- protection bits editor (task 4.3) ---------------------------------------

// The eight flags in KS1.3 List order, with their raw key codes so a
// letter key toggles the flag (h s p a r w e d).
static const struct {
	ULONG bit;
	UBYTE rawkey;
	char letter;
	const char *name;
} prot_flags[8] = {
	{ 1UL << 7, 0x25, 'h', "hidden" },
	{ 1UL << 6, 0x21, 's', "script" },
	{ 1UL << 5, 0x19, 'p', "pure" },
	{ 1UL << 4, 0x20, 'a', "archived" },
	{ 1UL << 3, 0x13, 'r', "readable" },
	{ 1UL << 2, 0x11, 'w', "writable" },
	{ 1UL << 1, 0x12, 'e', "executable" },
	{ 1UL << 0, 0x22, 'd', "deletable" },
};

#define ID_FLAG0 10

int fm_edit_prot(struct Window *parent, const char *title, const char *what,
		 ULONG avail, ULONG *prot) {
	static struct Gadget flag[8];
	static struct button ok, cancel;
	struct NewWindow nw;
	struct Window *w;
	ULONG bits = *prot;
	WORD col_w, row0, bw, bh, x0 = 14;
	int i, nshown = 0, result = -1;
	int slot[8]; // dialog position of each shown flag, -1 = not offered

	font_metrics();
	col_w = (WORD)(17 * fw);
	row0 = (WORD)(14 + rh + 8);
	bw = (WORD)(10 * fw);
	bh = (WORD)(rh + 4);

	// One borderless hit box per offered flag (the "[x] r readable" text
	// is drawn by us so its state can be repainted in place).
	for (i = 0; i < 8; i++) {
		slot[i] = -1;
		if (!(avail & prot_flags[i].bit))
			continue;
		slot[i] = nshown;
		memset(&flag[nshown], 0, sizeof(flag[nshown]));
		flag[nshown].LeftEdge = (WORD)(x0 + (nshown & 1) * col_w);
		flag[nshown].TopEdge = (WORD)(row0 + (nshown >> 1) * (rh + 2));
		flag[nshown].Width = (WORD)(col_w - fw);
		flag[nshown].Height = rh;
		flag[nshown].Flags = GFLG_GADGHNONE;
		flag[nshown].Activation = GACT_RELVERIFY;
		flag[nshown].GadgetType = GTYP_BOOLGADGET;
		flag[nshown].GadgetID = (UWORD)(ID_FLAG0 + i);
		if (nshown)
			flag[nshown - 1].NextGadget = &flag[nshown];
		nshown++;
	}

	memset(&nw, 0, sizeof(nw));
	nw.Width = (WORD)(2 * col_w + 2 * x0);
	nw.Height = (WORD)(row0 + ((nshown + 1) >> 1) * (rh + 2) + 8 + bh + 8);
	make_button(&ok, x0, (WORD)(nw.Height - bh - 6), bw, bh, "OK", ID_OK);
	make_button(&cancel, (WORD)(nw.Width - bw - x0),
		    (WORD)(nw.Height - bh - 6), bw, bh, "Cancel", ID_CANCEL);
	if (nshown)
		flag[nshown - 1].NextGadget = &ok.g;
	ok.g.NextGadget = &cancel.g;
	centre_on_screen(&nw);
	nw.DetailPen = (UBYTE)-1;
	nw.BlockPen = (UBYTE)-1;
	nw.IDCMPFlags = IDCMP_GADGETUP | IDCMP_RAWKEY;
	nw.Flags = WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_ACTIVATE
		   | WFLG_SMART_REFRESH | WFLG_NOCAREREFRESH | WFLG_RMBTRAP;
	nw.FirstGadget = nshown ? &flag[0] : &ok.g;
	nw.Title = (UBYTE *)title;
	nw.Type = WBENCHSCREEN;
	w = OpenWindow(&nw);
	fm_sys_sample(); // task 7.3: chip with the dialog open
	if (!w)
		return 0;
	text_at(w->RPort, x0, 14, what, 30, PEN_TEXT, PEN_BG);

#define DRAW_FLAG(k)                                                         \
	do {                                                                 \
		char lab[20];                                                \
		int q = 0;                                                   \
		const char *s = prot_flags[k].name;                          \
		lab[q++] = '[';                                              \
		lab[q++] = (bits & prot_flags[k].bit) ? 'x' : ' ';           \
		lab[q++] = ']';                                              \
		lab[q++] = ' ';                                              \
		lab[q++] = prot_flags[k].letter;                             \
		lab[q++] = ' ';                                              \
		while (*s && q < 19)                                         \
			lab[q++] = *s++;                                     \
		lab[q] = 0;                                                  \
		text_at(w->RPort, flag[slot[k]].LeftEdge,                    \
			flag[slot[k]].TopEdge, lab, 16, PEN_TEXT, PEN_BG);   \
	} while (0)

	for (i = 0; i < 8; i++)
		if (slot[i] >= 0)
			DRAW_FLAG(i);

	while (result < 0) {
		struct IntuiMessage *m;
		WaitPort(w->UserPort);
		while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
			ULONG cls = m->Class;
			UWORD code = m->Code;
			struct Gadget *g = (struct Gadget *)m->IAddress;
			int toggle = -1;
			ReplyMsg((struct Message *)m);
			if (cls == IDCMP_GADGETUP) {
				if (g->GadgetID == ID_OK)
					result = 1;
				else if (g->GadgetID == ID_CANCEL)
					result = 0;
				else
					toggle = g->GadgetID - ID_FLAG0;
			} else if (cls == IDCMP_RAWKEY) {
				if (code == RAW_RETURN)
					result = 1;
				else if (code == RAW_ESC)
					result = 0;
				else
					for (i = 0; i < 8; i++)
						if (code == prot_flags[i].rawkey
							&& slot[i] >= 0)
							toggle = i;
			}
			if (toggle >= 0 && result < 0) {
				bits ^= prot_flags[toggle].bit;
				DRAW_FLAG(toggle);
			}
		}
	}
#undef DRAW_FLAG
	drain(w);
	close_dialog(w, parent);
	if (result)
		*prot = bits;
	return result;
}

// ---- properties card ---------------------------------------------------------------

#define CARD_COLS 46   // window width in characters
#define CARD_LABEL 14  // label column
static struct Window *card, *card_parent;
static struct button card_ok;
static WORD card_x, card_y;
static int card_closed;

int fm_card_open(struct Window *parent, const char *title, int lines) {
	struct NewWindow nw;
	WORD bw, bh;

	font_metrics();
	if (lines > FM_CARD_MAX_LINES)
		lines = FM_CARD_MAX_LINES;
	card_x = 14;
	card_y = 14;
	bw = (WORD)(10 * fw);
	bh = (WORD)(rh + 4);
	memset(&nw, 0, sizeof(nw));
	nw.Width = (WORD)(CARD_COLS * fw + 2 * card_x);
	nw.Height = (WORD)(card_y + lines * rh + 8 + bh + 8);
	make_button(&card_ok, (WORD)((nw.Width - bw) / 2),
		    (WORD)(nw.Height - bh - 6), bw, bh, "OK", ID_OK);
	centre_on_screen(&nw);
	nw.DetailPen = (UBYTE)-1;
	nw.BlockPen = (UBYTE)-1;
	nw.IDCMPFlags = IDCMP_GADGETUP | IDCMP_RAWKEY | IDCMP_CLOSEWINDOW;
	nw.Flags = WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET
		   | WFLG_ACTIVATE | WFLG_SMART_REFRESH | WFLG_NOCAREREFRESH
		   | WFLG_RMBTRAP;
	nw.FirstGadget = &card_ok.g;
	nw.Title = (UBYTE *)title;
	nw.Type = WBENCHSCREEN;
	card = OpenWindow(&nw);
	fm_sys_sample(); // task 7.3: chip with the dialog open
	card_parent = parent;
	card_closed = 0;
	return card != 0;
}

void fm_card_line(int i, const char *label, const char *value) {
	if (!card)
		return;
	text_at(card->RPort, card_x, (WORD)(card_y + i * rh), label,
		CARD_LABEL, PEN_TEXT, PEN_BG);
	text_at(card->RPort, (WORD)(card_x + CARD_LABEL * fw),
		(WORD)(card_y + i * rh), value, CARD_COLS - CARD_LABEL,
		PEN_TEXT, PEN_BG);
}

void fm_card_bar(int i, ULONG part, ULONG whole) {
	struct RastPort *rp;
	WORD x0, y0, w, h, fill;
	if (!card)
		return;
	rp = card->RPort;
	x0 = (WORD)(card_x + CARD_LABEL * fw);
	y0 = (WORD)(card_y + i * rh + 1);
	w = (WORD)((CARD_COLS - CARD_LABEL) * fw - 4);
	h = (WORD)(rh - 3);
	// Scale in 1/1024ths so large volumes do not overflow 32 bits.
	fill = whole ? (WORD)(((part >> 10) * (ULONG)(w - 2))
			      / ((whole >> 10) ? (whole >> 10) : 1)) : 0;
	if (fill > w - 2)
		fill = (WORD)(w - 2);
	SetAPen(rp, PEN_BG);
	RectFill(rp, x0, y0, (WORD)(x0 + w), (WORD)(y0 + h));
	SetAPen(rp, PEN_TEXT);
	Move(rp, x0, y0);
	Draw(rp, (WORD)(x0 + w), y0);
	Draw(rp, (WORD)(x0 + w), (WORD)(y0 + h));
	Draw(rp, x0, (WORD)(y0 + h));
	Draw(rp, x0, y0);
	if (fill > 0) {
		SetAPen(rp, (UBYTE)(rp->BitMap->Depth >= 2 ? 3 : PEN_TEXT));
		RectFill(rp, (WORD)(x0 + 1), (WORD)(y0 + 1),
			 (WORD)(x0 + fill), (WORD)(y0 + h - 1));
	}
}

int fm_card_poll(void) {
	struct IntuiMessage *m;
	if (!card)
		return 1;
	while ((m = (struct IntuiMessage *)GetMsg(card->UserPort))) {
		ULONG cls = m->Class;
		UWORD code = m->Code;
		ReplyMsg((struct Message *)m);
		if (cls == IDCMP_GADGETUP || cls == IDCMP_CLOSEWINDOW
		    || (cls == IDCMP_RAWKEY
			&& (code == RAW_ESC || code == RAW_RETURN)))
			card_closed = 1;
	}
	return card_closed;
}

void fm_card_wait(void) {
	while (card && !fm_card_poll())
		WaitPort(card->UserPort);
}

void fm_card_close(void) {
	if (!card)
		return;
	drain(card);
	close_dialog(card, card_parent);
	card = 0;
}

// ---- drawer picker (Copy To / Move To) ------------------------------------------
// Layout, top to bottom: the header line ("Copy X to:"); "Drawer:" and a
// text field with the location shown (type a path, Return goes there); a
// column of volumes (one click jumps there) beside the list of drawers of
// the location (with a scroller); the destination line; Parent / OK /
// Cancel.

#define PICK_MAX 160    // entries one location shows
#define PICK_COLS 38    // drawer list width in characters
#define VOL_COLS 14     // volume column width in characters
#define PICK_ROOTS 16   // volumes
#define PATH_LABEL 8    // "Drawer: "
#define ID_PARENT 20
#define ID_PROP 21
#define ID_PATH 22
#define RAW_LEFT 0x4F
#define RAW_RIGHT 0x4E
#define RAW_BS 0x41
#define PK_ARCHIVE 1    // kind: a file some provider browses
#define PK_VOLUME 2     // kind: a volume at the top level

struct pick_list { // AllocMem'd while the picker is open (512K budget)
	char name[PICK_MAX][FM_MAX_NAME];
	UBYTE kind[PICK_MAX];
	UWORD order[PICK_MAX]; // sorted by name
	char vol[PICK_ROOTS][FM_MAX_NAME];
	char vdev[PICK_ROOTS][FM_MAX_DEV];
};
static struct pick_list *pl;
static UWORD pick_count, pick_top, pick_rows, nvol;
static int pick_sel, pick_more; // selected row (-1 none); list cut short
static char pick_cur[FM_MAX_PATH]; // location shown; "" = the volumes
static struct Window *pick_w;
static WORD lx, ly, lw, lh, vx, vw, dest_y; // drawer list, volume column
static struct Gadget prop_g, path_g;
static struct PropInfo prop_i;
static struct Image prop_knob;
static struct StringInfo path_si;
static UBYTE path_buf[FM_MAX_PATH], path_undo[FM_MAX_PATH],
	path_work[FM_MAX_PATH];


// 1 if s starts with the n characters of pre, case ignored (AmigaDOS).
static int prefix_ci(const char *s, const char *pre, int n) {
	while (n-- > 0)
		if (lower(*s++) != lower(*pre++))
			return 0;
	return 1;
}

static void with_colon(char *out, const char *name) {
	int l = (int)strlen(name);
	if (l > FM_MAX_NAME - 1)
		l = FM_MAX_NAME - 1;
	memcpy(out, name, (unsigned long)l);
	out[l++] = ':';
	out[l] = 0;
}

// pick_cur's entry i as a location: "Vol:", "Dir/Sub", "Dir/X.zip/".
static int pick_entry_path(int i, char *out) {
	int k = pl->order[i], l;
	if (pl->kind[k] == PK_VOLUME) {
		with_colon(out, pl->name[k]);
		return 0;
	}
	if (fm_path_join(out, pick_cur, pl->name[k]))
		return 1;
	if (pl->kind[k] == PK_ARCHIVE) { // the location inside the file
		l = (int)strlen(out);
		if (l >= FM_MAX_PATH - 1)
			return 1;
		out[l++] = '/';
		out[l] = 0;
	}
	return 0;
}

static void pick_add(const char *name, UBYTE kind) {
	int i, j;
	if (pick_count >= PICK_MAX) {
		pick_more = 1;
		return;
	}
	for (i = 0; i < FM_MAX_NAME - 1 && name[i]; i++)
		pl->name[pick_count][i] = name[i];
	pl->name[pick_count][i] = 0;
	pl->kind[pick_count] = kind;
	// insertion into the sorted order
	for (j = pick_count; j > 0 && name_cmp(pl->name[pl->order[j - 1]],
					       name) > 0; j--)
		pl->order[j] = pl->order[j - 1];
	pl->order[j] = pick_count++;
}

static void pick_text(WORD x, WORD y, const char *s, int cols, int inv) {
	text_at(pick_w->RPort, x, y, s, cols, inv ? PEN_BG : PEN_TEXT,
		inv ? PEN_TEXT : PEN_BG);
}

// Destination: the selected entry, or the location itself.
static int pick_dest(char *out) {
	if (pick_sel >= 0)
		return pick_entry_path(pick_sel, out) == 0;
	if (!pick_cur[0])
		return 0;
	memcpy(out, pick_cur, FM_MAX_PATH);
	return 1;
}

static void pick_draw_dest(void) {
	static char d[FM_MAX_PATH], line[FM_MAX_PATH + 8];
	int n = 0, l;
	const char *s = pick_dest(d) ? d : "(choose a drawer)";
	memcpy(line, "To: ", 4);
	n = 4;
	l = (int)strlen(s);
	if (l > VOL_COLS + PICK_COLS - 2) // the end of a long path matters most
		s += l - (VOL_COLS + PICK_COLS - 2);
	while (*s)
		line[n++] = *s++;
	line[n] = 0;
	pick_text(vx, dest_y, line, VOL_COLS + PICK_COLS + 2, 0);
}

// The volume column: the volume pick_cur is on is shown inverse.
static void pick_draw_volumes(void) {
	static char vn[FM_MAX_NAME + 2];
	int r, cl;
	for (r = 0; r < pick_rows; r++) {
		if (r < nvol) {
			with_colon(vn, pl->vol[r]);
			cl = (int)strlen(vn);
			pick_text(vx, (WORD)(ly + r * rh), vn, VOL_COLS - 1,
				  pick_cur[0] && prefix_ci(pick_cur, vn, cl));
		} else {
			pick_text(vx, (WORD)(ly + r * rh), "", VOL_COLS - 1, 0);
		}
	}
}

static void pick_draw_list(void) {
	int r, i;
	for (r = 0; r < pick_rows; r++) {
		i = pick_top + r;
		if (i < pick_count) {
			static char vn[FM_MAX_NAME + 2];
			const char *nm = pl->name[pl->order[i]];
			if (pl->kind[pl->order[i]] == PK_VOLUME) { // "Work:"
				with_colon(vn, nm);
				nm = vn;
			}
			pick_text(lx, (WORD)(ly + r * rh), nm, PICK_COLS - 2,
				  i == pick_sel);
		} else if (i == pick_count && pick_more)
			pick_text(lx, (WORD)(ly + r * rh), "(more not shown)",
				  PICK_COLS - 2, 0);
		else if (r == 0 && !pick_count)
			pick_text(lx, (WORD)(ly + r * rh),
				  pick_cur[0] ? "(no drawers here)" : "(no volumes)",
				  PICK_COLS - 2, 0);
		else
			pick_text(lx, (WORD)(ly + r * rh), "", PICK_COLS - 2, 0);
	}
	pick_draw_dest();
}

static UWORD pick_lines(void) { return (UWORD)(pick_count + (pick_more ? 1 : 0)); }

static void pick_sync_prop(void) {
	UWORD total = pick_lines(), body, pot = 0;
	if (total <= pick_rows) {
		body = MAXBODY;
	} else {
		body = (UWORD)(((ULONG)pick_rows * MAXBODY) / total);
		pot = (UWORD)(((ULONG)pick_top * MAXPOT) / (total - pick_rows));
	}
	NewModifyProp(&prop_g, pick_w, 0, AUTOKNOB | FREEVERT, 0, pot, 0, body, 1);
}

static void pick_from_prop(void) {
	UWORD total = pick_lines(), top;
	if (total <= pick_rows)
		return;
	top = (UWORD)(((ULONG)prop_i.VertPot * (total - pick_rows) + 0x7FFF)
		      >> 16);
	if (top != pick_top) {
		pick_top = top;
		pick_draw_list();
	}
}

// The text field shows the location (its end, when long).
static void pick_show_path(void) {
	int l = (int)strlen(pick_cur), vis = PICK_COLS + VOL_COLS - PATH_LABEL;
	memcpy(path_buf, pick_cur, FM_MAX_PATH);
	path_si.BufferPos = (WORD)l;
	path_si.DispPos = (WORD)(l > vis ? l - vis : 0);
	RefreshGList(&path_g, pick_w, 0, 1);
}

// Read the drawers (and archives) of pick_cur, or the volumes.
static void pick_load(void) {
	static char cpath[FM_MAX_PATH];
	const struct fm_provider_ops *p;
	struct fm_file *d;
	struct fm_entry e;
	int i;

	pick_count = 0;
	pick_top = 0;
	pick_sel = -1;
	pick_more = 0;
	pick_show_path();
	pick_draw_volumes();
	pick_text(lx, ly, "Reading...", PICK_COLS - 2, 0);
	fm_busy_pointer(pick_w, 1);
	if (!pick_cur[0]) {
		for (i = 0; i < nvol; i++)
			pick_add(pl->vol[i], PK_VOLUME);
	} else if ((p = fm_provider_for_path(pick_cur))
		   && (d = p->opendir(pick_cur))) {
		while (p->readdir(d, &e) > 0) {
			if (e.is_dir)
				pick_add((const char *)e.name, 0);
			else if (!fm_path_join(cpath, pick_cur, (const char *)e.name)
				 && fm_provider_browsable(cpath))
				pick_add((const char *)e.name, PK_ARCHIVE);
		}
		p->closedir(d);
	}
	fm_busy_pointer(pick_w, 0);
	pick_draw_list();
	pick_sync_prop();
}

static void pick_enter(int i) {
	static char np[FM_MAX_PATH];
	if (i < 0 || i >= pick_count || pick_entry_path(i, np))
		return;
	memcpy(pick_cur, np, FM_MAX_PATH);
	pick_load();
}

static void pick_select(int i) {
	if (i < -1 || i >= pick_count)
		return;
	pick_sel = i;
	if (i >= 0 && i < pick_top)
		pick_top = (UWORD)i;
	else if (i >= pick_top + pick_rows)
		pick_top = (UWORD)(i - pick_rows + 1);
	pick_draw_list();
	pick_sync_prop();
}

// Up one level: "Vol:" -> the volumes; "Vol:A/B" -> "Vol:A"; an archive's
// inside "Vol:A/X.zip/" -> "Vol:A"; "Vol:A/X.zip/D" -> "Vol:A/X.zip/".
static void pick_parent(void) {
	static char was[FM_MAX_PATH], ep[FM_MAX_PATH];
	int l = (int)strlen(pick_cur), cut, i;
	if (!l)
		return;
	memcpy(was, pick_cur, FM_MAX_PATH);
	if (pick_cur[l - 1] == ':') {
		pick_cur[0] = 0;
	} else {
		if (pick_cur[l - 1] == '/')
			l--; // an archive root: up to the archive's drawer
		cut = l;
		while (cut > 0 && pick_cur[cut - 1] != '/' && pick_cur[cut - 1] != ':')
			cut--;
		if (cut > 0 && pick_cur[cut - 1] == '/') {
			// "X.zip/" is a location of its own provider: keep the '/'
			const struct fm_provider_ops *a, *b;
			pick_cur[cut] = 0;
			pick_cur[cut - 1] = 0;
			a = fm_provider_for_path(pick_cur);
			pick_cur[cut - 1] = '/';
			b = fm_provider_for_path(pick_cur);
			if (a == b)
				pick_cur[cut - 1] = 0;
		} else {
			pick_cur[cut] = 0;
		}
	}
	pick_load();
	// Select where we came from, so Parent then OK is easy to undo.
	for (i = 0; i < pick_count; i++)
		if (!pick_entry_path(i, ep) && fm_path_same(ep, was)) {
			pick_select(i);
			break;
		}
}

// The text field was entered: go to the location typed, if it can be
// listed. "Work" (no ':') is taken as a volume name, "" as the volumes.
// Returns 0 (and beeps, the field back as it was) when it cannot.
static int pick_goto_typed(void) {
	static char np[FM_MAX_PATH];
	const struct fm_provider_ops *p, *q;
	struct fm_file *d;
	int l = 0, colon = 0, i;

	for (i = 0; path_buf[i] && l < FM_MAX_PATH - 2; i++) {
		if (path_buf[i] < ' ')
			continue; // (an Esc typed on KS1.3)
		if (path_buf[i] == ':')
			colon = 1;
		np[l++] = (char)path_buf[i];
	}
	np[l] = 0;
	if (l && !colon)
		np[l++] = ':', np[l] = 0;
	if (l > 1 && np[l - 1] == '/') { // "Dir/" -> "Dir", but keep "X.zip/"
		np[l - 1] = 0;
		p = fm_provider_for_path(np);
		np[l - 1] = '/';
		q = fm_provider_for_path(np);
		if (p == q)
			np[--l] = 0;
	}
	if (l) {
		p = fm_provider_for_path(np);
		if (!p || !(d = p->opendir(np))) {
			DisplayBeep(pick_w->WScreen);
			pick_show_path();
			return 0;
		}
		p->closedir(d);
	}
	memcpy(pick_cur, np, FM_MAX_PATH);
	pick_load();
	return 1;
}

void fm_string_esc(struct Gadget *g, struct StringInfo *si,
		   struct StringExtend *sx, struct Hook *hook, UBYTE *work) {
	if (IntuitionBase->LibNode.lib_Version < 37 || !GfxBase
	    || !GfxBase->DefaultFont)
		return; // 1.3: Esc arrives in the buffer as ESC_CODE
	memset(sx, 0, sizeof(*sx));
	memset(hook, 0, sizeof(*hook));
	hook->h_Entry = (HOOKFUNC)fm_esc_hook_entry;
	sx->Font = GfxBase->DefaultFont;
	sx->Pens[0] = sx->ActivePens[0] = PEN_TEXT;
	sx->Pens[1] = sx->ActivePens[1] = PEN_BG;
	sx->EditHook = hook;
	sx->WorkBuffer = work;
	si->Extension = sx;
	g->Flags |= GFLG_STRINGEXTEND;
}

int fm_pick_drawer(struct Window *parent, const char *title, const char *what,
		   const char *ok_label, char *path) {
	static struct button parent_b, ok, cancel;
	static WORD frame_xy[10], vframe_xy[10], pframe_xy[10];
	static struct Border frame, vframe, pframe;
	static struct StringExtend sx_ext;
	static struct Hook esc_hook;
	static char d[FM_MAX_PATH];
	struct NewWindow nw;
	struct Screen wb;
	WORD bw, bh, pw = 16, path_y, path_x, path_w;
	ULONG last_s = 0, last_m = 0;
	int last_row = -2, result = -1, i;

	pl = (struct pick_list *)AllocMem(sizeof(*pl), MEMF_PUBLIC | MEMF_CLEAR);
	if (!pl)
		return -1;
	font_metrics();
	memset(&wb, 0, sizeof(wb));
	if (!GetScreenData((APTR)&wb, sizeof(wb), WBENCHSCREEN, 0))
		wb.Height = 200;
	pick_rows = wb.Height >= 240 ? 10 : 6;
	bw = (WORD)(11 * fw);
	bh = (WORD)(rh + 4);
	vx = 14;
	vw = (WORD)((VOL_COLS - 1) * fw);
	path_y = (WORD)(14 + rh + 6);
	path_x = (WORD)(vx + PATH_LABEL * fw);
	path_w = (WORD)((VOL_COLS + PICK_COLS - PATH_LABEL) * fw);
	lx = (WORD)(vx + VOL_COLS * fw + 4);
	ly = (WORD)(path_y + rh + 10);
	lw = (WORD)((PICK_COLS - 2) * fw);
	lh = (WORD)(pick_rows * rh);
	dest_y = (WORD)(ly + lh + 6);

	memset(&nw, 0, sizeof(nw));
	nw.Width = (WORD)(lx + lw + 4 + pw + 14);
	nw.Height = (WORD)(dest_y + rh + 6 + bh + 6);

	// Frames, drawn with DrawBorder relative to (0, 0).
#define BOX(xy, x0, y0, x1, y1) do {                                       \
		xy[0] = (x0); xy[1] = (y0); xy[2] = (x1); xy[3] = (y0);     \
		xy[4] = (x1); xy[5] = (y1); xy[6] = (x0); xy[7] = (y1);     \
		xy[8] = (x0); xy[9] = (y0); } while (0)
	BOX(frame_xy, (WORD)(lx - 3), (WORD)(ly - 3), (WORD)(lx + lw + 4 + pw + 1),
	    (WORD)(ly + lh + 2));
	BOX(vframe_xy, (WORD)(vx - 3), (WORD)(ly - 3), (WORD)(vx + vw + 2),
	    (WORD)(ly + lh + 2));
	BOX(pframe_xy, (WORD)(path_x - 3), (WORD)(path_y - 2),
	    (WORD)(path_x + path_w + 2), (WORD)(path_y + rh));
#undef BOX
	memset(&frame, 0, sizeof(frame));
	frame.FrontPen = PEN_TEXT;
	frame.DrawMode = JAM1;
	frame.Count = 5;
	frame.XY = frame_xy;
	vframe = frame;
	vframe.XY = vframe_xy;
	pframe = frame;
	pframe.XY = pframe_xy;
	frame.NextBorder = &vframe;
	vframe.NextBorder = &pframe;

	memset(&prop_i, 0, sizeof(prop_i));
	prop_i.Flags = AUTOKNOB | FREEVERT;
	prop_i.VertBody = MAXBODY;
	memset(&prop_g, 0, sizeof(prop_g));
	prop_g.LeftEdge = (WORD)(lx + lw + 4);
	prop_g.TopEdge = ly;
	prop_g.Width = pw;
	prop_g.Height = lh;
	prop_g.Flags = GFLG_GADGHNONE;
	prop_g.Activation = GACT_RELVERIFY | GACT_IMMEDIATE | GACT_FOLLOWMOUSE;
	prop_g.GadgetType = GTYP_PROPGADGET;
	prop_g.GadgetRender = (APTR)&prop_knob;
	prop_g.SpecialInfo = (APTR)&prop_i;
	prop_g.GadgetID = ID_PROP;

	memset(&path_si, 0, sizeof(path_si));
	memset(path_buf, 0, sizeof(path_buf));
	path_si.Buffer = path_buf;
	path_si.UndoBuffer = path_undo;
	path_si.MaxChars = FM_MAX_PATH;
	memset(&path_g, 0, sizeof(path_g));
	path_g.LeftEdge = path_x;
	path_g.TopEdge = path_y;
	path_g.Width = path_w;
	path_g.Height = (WORD)(rh - 1);
	path_g.Flags = GFLG_GADGHCOMP;
	path_g.Activation = GACT_RELVERIFY;
	path_g.GadgetType = GTYP_STRGADGET;
	path_g.SpecialInfo = (APTR)&path_si;
	path_g.GadgetID = ID_PATH;
	if (IntuitionBase->LibNode.lib_Version >= 37 && GfxBase
	    && GfxBase->DefaultFont) { // Esc in the field cancels (see above)
		memset(&sx_ext, 0, sizeof(sx_ext));
		memset(&esc_hook, 0, sizeof(esc_hook));
		esc_hook.h_Entry = (HOOKFUNC)fm_esc_hook_entry;
		sx_ext.Font = GfxBase->DefaultFont;
		sx_ext.Pens[0] = sx_ext.ActivePens[0] = PEN_TEXT;
		sx_ext.Pens[1] = sx_ext.ActivePens[1] = PEN_BG;
		sx_ext.EditHook = &esc_hook;
		sx_ext.WorkBuffer = path_work;
		path_si.Extension = &sx_ext;
		path_g.Flags |= GFLG_STRINGEXTEND;
	}

	make_button(&parent_b, vx, (WORD)(nw.Height - bh - 6), bw, bh, "Parent",
		    ID_PARENT);
	make_button(&ok, (WORD)((nw.Width - bw) / 2), (WORD)(nw.Height - bh - 6),
		    bw, bh, ok_label, ID_OK);
	make_button(&cancel, (WORD)(nw.Width - bw - vx), (WORD)(nw.Height - bh - 6),
		    bw, bh, "Cancel", ID_CANCEL);
	path_g.NextGadget = &prop_g;
	prop_g.NextGadget = &parent_b.g;
	parent_b.g.NextGadget = &ok.g;
	ok.g.NextGadget = &cancel.g;
	centre_on_screen(&nw);
	nw.DetailPen = (UBYTE)-1;
	nw.BlockPen = (UBYTE)-1;
	nw.IDCMPFlags = IDCMP_GADGETUP | IDCMP_GADGETDOWN | IDCMP_MOUSEMOVE
			| IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY | IDCMP_CLOSEWINDOW;
	nw.Flags = WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET
		   | WFLG_ACTIVATE | WFLG_SMART_REFRESH | WFLG_NOCAREREFRESH
		   | WFLG_RMBTRAP;
	nw.FirstGadget = &path_g;
	nw.Title = (UBYTE *)title;
	nw.Type = WBENCHSCREEN;
	pick_w = OpenWindow(&nw);
	fm_sys_sample(); // task 7.3: chip with the dialog open
	if (!pick_w) {
		FreeMem(pl, sizeof(*pl));
		pl = 0;
		return -1;
	}
	DrawBorder(pick_w->RPort, &frame, 0, 0);
	pick_text(vx, 14, what, VOL_COLS + PICK_COLS, 0);
	pick_text(vx, path_y, "Drawer:", PATH_LABEL - 1, 0);
	nvol = (UWORD)fm_provider_roots(pl->vol, pl->vdev, PICK_ROOTS);
	if ((WORD)nvol < 0)
		nvol = 0;
	for (i = 1; i < nvol; i++) { // by name, as the tree shows them
		int j;
		static char t[FM_MAX_NAME];
		memcpy(t, pl->vol[i], FM_MAX_NAME);
		for (j = i; j > 0 && name_cmp(pl->vol[j - 1], t) > 0; j--)
			memcpy(pl->vol[j], pl->vol[j - 1], FM_MAX_NAME);
		memcpy(pl->vol[j], t, FM_MAX_NAME);
	}
	memcpy(pick_cur, path, FM_MAX_PATH);
	pick_load();

	while (result < 0) {
		struct IntuiMessage *m;
		WaitPort(pick_w->UserPort);
		while (result < 0
		       && (m = (struct IntuiMessage *)GetMsg(pick_w->UserPort))) {
			ULONG cls = m->Class, s = m->Seconds, us = m->Micros;
			UWORD code = m->Code;
			WORD mx = m->MouseX, my = m->MouseY;
			struct Gadget *g = (struct Gadget *)m->IAddress;
			ReplyMsg((struct Message *)m);
			switch (cls) {
			case IDCMP_CLOSEWINDOW:
				result = 0;
				break;
			case IDCMP_GADGETUP:
				if (g->GadgetID == ID_OK)
					result = 1;
				else if (g->GadgetID == ID_CANCEL)
					result = 0;
				else if (g->GadgetID == ID_PARENT)
					pick_parent();
				else if (g->GadgetID == ID_PROP)
					pick_from_prop();
				else if (g->GadgetID == ID_PATH) {
					int esc = code == ESC_CODE;
					for (i = 0; path_buf[i]; i++)
						if (path_buf[i] == ESC_CODE)
							esc = 1; // KS1.3: Esc typed in
					if (esc)
						result = 0;
					else
						pick_goto_typed();
				}
				break;
			case IDCMP_GADGETDOWN:
			case IDCMP_MOUSEMOVE:
				pick_from_prop();
				break;
			case IDCMP_MOUSEBUTTONS:
				if (code != SELECTDOWN || my < ly || my >= ly + lh)
					break;
				if (mx >= vx && mx < vx + vw) { // a volume: go there
					int r = fm_divw(my - ly, rh);
					if (r < nvol) {
						with_colon(pick_cur, pl->vol[r]);
						pick_load();
					}
					last_row = -2;
				} else if (mx >= lx && mx < lx + lw) {
					int row = pick_top + fm_divw(my - ly, rh);
					if (row >= pick_count) {
						pick_select(-1);
						last_row = -2;
					} else if (row == last_row
						   && DoubleClick(last_s, last_m, s, us)) {
						last_row = -2;
						pick_enter(row); // double-click: open it
					} else {
						pick_select(row);
						last_row = row;
						last_s = s;
						last_m = us;
					}
				}
				break;
			case IDCMP_RAWKEY:
				if (code == RAW_ESC)
					result = 0;
				else if (code == RAW_RETURN)
					result = 1;
				else if (code == RAW_UP && pick_count)
					pick_select(pick_sel > 0 ? pick_sel - 1 : 0);
				else if (code == RAW_DOWN && pick_count)
					pick_select(pick_sel + 1 < pick_count
						    ? pick_sel + 1 : pick_count - 1);
				else if (code == RAW_RIGHT)
					pick_enter(pick_sel);
				else if (code == RAW_LEFT || code == RAW_BS)
					pick_parent();
				break;
			}
			if (result == 1 && !pick_dest(d)) {
				DisplayBeep(pick_w->WScreen); // no drawer chosen yet
				result = -1;
			}
		}
	}
	if (result == 1)
		memcpy(path, d, FM_MAX_PATH);
	drain(pick_w);
	close_dialog(pick_w, parent);
	pick_w = 0;
	FreeMem(pl, sizeof(*pl));
	pl = 0;
	return result;
}

// ---- wait pointer ------------------------------------------------------------
// 3.0+: Intuition's own busy pointer, shown after a short delay (quick
// actions do not flicker). Earlier Kickstarts: a 16x16 clock sprite, which
// SetPointer needs in chip memory (copied there on first use).

static const UWORD wait_sprite[] = {
	0x0000, 0x0000, // position/control words
	0x0400, 0x07C0, 0x0000, 0x07C0, 0x0100, 0x0380, 0x0000, 0x07E0,
	0x07C0, 0x1FF8, 0x1FF0, 0x3FEC, 0x3FF8, 0x7FDE, 0x3FF8, 0x7FBE,
	0x7FFC, 0xFF7F, 0x7EFC, 0xFFFF, 0x7FFC, 0xFFFF, 0x3FF8, 0x7FFE,
	0x3FF8, 0x7FFE, 0x1FF0, 0x3FFC, 0x07C0, 0x1FF8, 0x0000, 0x07E0,
	0x0000, 0x0000, // end
};
static UWORD *wait_chip;

void fm_busy_pointer(struct Window *w, int on) {
	if (!w)
		return;
	if (IntuitionBase->LibNode.lib_Version >= 39) {
		struct TagItem t[3];
		t[0].ti_Tag = WA_BusyPointer;
		t[0].ti_Data = (ULONG)(on != 0);
		t[1].ti_Tag = WA_PointerDelay;
		t[1].ti_Data = (ULONG)(on != 0);
		t[2].ti_Tag = TAG_DONE;
		SetWindowPointerA(w, t);
		return;
	}
	if (!on) {
		ClearPointer(w);
		return;
	}
	if (!wait_chip) {
		wait_chip = (UWORD *)AllocMem(sizeof(wait_sprite), MEMF_CHIP);
		if (!wait_chip)
			return;
		memcpy(wait_chip, wait_sprite, sizeof(wait_sprite));
	}
	SetPointer(w, wait_chip, 16, 16, -6, 0);
}

void fm_busy_free(void) {
	if (wait_chip)
		FreeMem(wait_chip, sizeof(wait_sprite));
	wait_chip = 0;
}
