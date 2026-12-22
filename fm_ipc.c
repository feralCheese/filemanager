// fm_ipc - drops between File Manager instances. See fm_ipc.h.
//
// The port is a MsgPort with this instance's window after it, in public
// memory, added under the name "FileManager.<n>". A drop message carries
// the drop point and the paths. It is never replied to: the receiver
// keeps it and frees it (public memory, freed by whoever holds it), so a
// sender that quits meanwhile leaves nothing dangling.
// Finding the window under the pointer uses layers.library WhichLayer() on
// the screen's layers (the front-most window there), under Forbid().
#include "support/gcc8_c_support.h"
#include "fm_ipc.h"

#include <exec/memory.h>
#include <exec/ports.h>
#include <graphics/layers.h>
#include <graphics/clip.h>
#include <inline/exec.h>
#include <inline/layers.h>

extern struct ExecBase *SysBase;
struct Library *LayersBase;

#define DROP_MAGIC 0x464D4450UL // "FMDP"
#define REFRESH_MAGIC 0x464D5246UL // "FMRF": re-read your listing

struct fm_port {
	struct MsgPort mp;
	struct Window *win;
	ULONG magic;
	char name[16];
};

struct fm_drop {
	struct Message msg;
	ULONG magic;
	WORD x, y;      // in the target window
	UWORD qual;     // keyboard qualifiers at the drop (Shift/Ctrl)
	UWORD from;     // the sender's number (for a refresh after a move)
	UWORD count;
	ULONG size;     // bytes of paths[]
	ULONG alloc;    // bytes of this message
	char paths[1];
};

static struct fm_port *me;
static int my_num;
static struct fm_drop *got; // the last drop received (ours to free)

static void port_name(char *o, int n) {
	memcpy(o, "FileManager.", 12);
	o[12] = (char)('0' + n);
	o[13] = 0;
}

int fm_ipc_open(struct Window *win) {
	char name[16];
	int n, sig;

	if (me)
		return my_num;
	if (!LayersBase)
		LayersBase = OpenLibrary((CONST_STRPTR)"layers.library", 0);
	me = (struct fm_port *)AllocMem(sizeof(*me), MEMF_PUBLIC | MEMF_CLEAR);
	if (!me)
		return 0;
	sig = AllocSignal(-1);
	if (sig < 0) {
		FreeMem(me, sizeof(*me));
		me = 0;
		return 0;
	}
	me->mp.mp_Node.ln_Type = NT_MSGPORT;
	me->mp.mp_Flags = PA_SIGNAL;
	me->mp.mp_SigBit = (UBYTE)sig;
	me->mp.mp_SigTask = FindTask(0);
	me->mp.mp_MsgList.lh_Head = (struct Node *)&me->mp.mp_MsgList.lh_Tail;
	me->mp.mp_MsgList.lh_Tail = 0;
	me->mp.mp_MsgList.lh_TailPred = (struct Node *)&me->mp.mp_MsgList.lh_Head;
	me->win = win;
	me->magic = DROP_MAGIC;
	Forbid();
	for (n = 1; n <= FM_IPC_MAX; n++) {
		port_name(name, n);
		if (!FindPort((CONST_STRPTR)name))
			break;
	}
	if (n > FM_IPC_MAX) {
		Permit();
		FreeSignal(sig);
		FreeMem(me, sizeof(*me));
		me = 0;
		return 0;
	}
	port_name(me->name, n);
	me->mp.mp_Node.ln_Name = me->name;
	AddPort(&me->mp);
	Permit();
	my_num = n;
	return n;
}

static void free_drop(struct fm_drop *d) {
	FreeMem(d, d->alloc);
}

void fm_ipc_close(void) {
	struct Message *m;
	if (!me)
		return;
	Forbid();
	RemPort(&me->mp);
	while ((m = GetMsg(&me->mp))) // drops nobody will handle now
		free_drop((struct fm_drop *)m);
	Permit();
	FreeSignal(me->mp.mp_SigBit);
	FreeMem(me, sizeof(*me));
	me = 0;
	if (got)
		free_drop(got);
	got = 0;
	if (LayersBase)
		CloseLibrary(LayersBase);
	LayersBase = 0;
}

ULONG fm_ipc_sigmask(void) {
	return me ? 1UL << me->mp.mp_SigBit : 0;
}

// The other instance whose window is front-most at screen (sx, sy):
// its port, under Forbid() (the caller's), or 0.
static struct fm_port *port_at(WORD sx, WORD sy, int *num) {
	struct Layer *l;
	struct Window *w;
	char name[16];
	int n;

	if (!me || !LayersBase)
		return 0;
	l = WhichLayer(&me->win->WScreen->LayerInfo, sx, sy);
	w = l ? l->Window : 0;
	if (!w || w == me->win)
		return 0;
	for (n = 1; n <= FM_IPC_MAX; n++) {
		struct fm_port *p;
		port_name(name, n);
		p = (struct fm_port *)FindPort((CONST_STRPTR)name);
		if (p && p != me && p->magic == DROP_MAGIC && p->win == w) {
			*num = n;
			return p;
		}
	}
	return 0;
}

int fm_ipc_window_at(WORD sx, WORD sy) {
	int num = 0;
	Forbid();
	port_at(sx, sy, &num);
	Permit();
	return num;
}

int fm_ipc_send_drop(WORD sx, WORD sy, const char *paths, ULONG size,
		     UWORD count, UWORD qual) {
	struct fm_drop *d;
	struct fm_port *target;
	ULONG alloc = sizeof(struct fm_drop) + size;
	int num = 0;

	if (!me)
		return 0;
	d = (struct fm_drop *)AllocMem(alloc, MEMF_PUBLIC | MEMF_CLEAR);
	if (!d)
		return -1;
	d->msg.mn_Node.ln_Type = NT_MESSAGE;
	d->msg.mn_ReplyPort = 0; // not replied to: the receiver frees it
	d->msg.mn_Length = (UWORD)(alloc > 0xFFFF ? 0xFFFF : alloc);
	d->magic = DROP_MAGIC;
	d->qual = qual;
	d->from = (UWORD)my_num;
	d->count = count;
	d->size = size;
	d->alloc = alloc;
	memcpy(d->paths, paths, size);
	Forbid();
	target = port_at(sx, sy, &num);
	if (target) {
		d->x = (WORD)(sx - target->win->LeftEdge);
		d->y = (WORD)(sy - target->win->TopEdge);
		PutMsg(&target->mp, &d->msg);
	}
	Permit();
	if (!target)
		FreeMem(d, alloc);
	return num;
}

int fm_ipc_send_refresh(int to) {
	struct fm_drop *d;
	struct fm_port *p;
	char name[16];
	int sent = 0;

	if (!me || to < 1 || to > FM_IPC_MAX || to == my_num)
		return 0;
	d = (struct fm_drop *)AllocMem(sizeof(*d), MEMF_PUBLIC | MEMF_CLEAR);
	if (!d)
		return 0;
	d->msg.mn_Node.ln_Type = NT_MESSAGE;
	d->magic = REFRESH_MAGIC;
	d->alloc = sizeof(*d);
	port_name(name, to);
	Forbid();
	p = (struct fm_port *)FindPort((CONST_STRPTR)name);
	if (p && p->magic == DROP_MAGIC) {
		PutMsg(&p->mp, &d->msg);
		sent = 1;
	}
	Permit();
	if (!sent)
		FreeMem(d, sizeof(*d));
	return sent;
}

int fm_ipc_next_drop(WORD *x, WORD *y, UWORD *count, const char **paths,
		     UWORD *qual, int *from) {
	struct fm_drop *d;

	if (!me)
		return 0;
	while ((d = (struct fm_drop *)GetMsg(&me->mp))) {
		if (d->alloc < sizeof(*d))
			continue; // not ours to understand (nor to free)
		if (d->magic == REFRESH_MAGIC) {
			free_drop(d);
			return 2;
		}
		if (d->magic != DROP_MAGIC)
			continue;
		if (got)
			free_drop(got);
		got = d;
		*x = d->x;
		*y = d->y;
		*count = d->count;
		*paths = d->paths;
		*qual = d->qual;
		*from = d->from;
		return 1;
	}
	return 0;
}
