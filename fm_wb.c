// fm_wb - drag and drop with Workbench. See fm_wb.h.
#include "support/gcc8_c_support.h"
#include "fm_str.h"
#include "fm_wb.h"
#include "fm_provider.h"
#include "fm_sys.h"

#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/ports.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <workbench/workbench.h>
#include <workbench/startup.h>
#include <devices/input.h>
#include <graphics/layers.h>
#include <graphics/clip.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/wb.h>
#include <inline/layers.h>
#define INPUT_BASE_NAME fm_input_base
#include <inline/input.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
extern struct Library *LayersBase; // fm_ipc opens it
struct Library *WorkbenchBase;
static struct Device *fm_input_base;
static struct IOStdReq input_io;

static struct MsgPort *port;
static struct AppWindow *appwin;
static struct Window *mywin;
static char *got;       // the last drop's paths
static ULONG got_size;

static int dos36(void) { return DOSBase->dl_lib.lib_Version >= 36; }

int fm_wb_open(struct Window *win) {
	mywin = win;
	if (SysBase->LibNode.lib_Version < 36 || !dos36())
		return 0;
	{ // quietly: 3.2 keeps workbench.library on disk (a bare floppy
	  // boot has none - no "insert volume" requester for it)
		APTR old = fm_sys_quiet();
		WorkbenchBase = OpenLibrary((CONST_STRPTR)"workbench.library", 36);
		fm_sys_loud(old);
	}
	if (!WorkbenchBase)
		return 0;
	if (!OpenDevice((CONST_STRPTR)"input.device", 0,
			(struct IORequest *)&input_io, 0))
		fm_input_base = input_io.io_Device; // PeekQualifier
	port = CreateMsgPort();
	if (port)
		appwin = AddAppWindowA(0, 0, win, port, 0);
	return appwin != 0;
}

void fm_wb_close(void) {
	struct Message *m;
	if (appwin)
		RemoveAppWindow(appwin);
	appwin = 0;
	if (port) {
		while ((m = GetMsg(port)))
			ReplyMsg(m);
		DeleteMsgPort(port);
	}
	port = 0;
	if (got)
		FreeMem(got, got_size);
	got = 0;
	if (fm_input_base)
		CloseDevice((struct IORequest *)&input_io);
	fm_input_base = 0;
	if (WorkbenchBase)
		CloseLibrary(WorkbenchBase);
	WorkbenchBase = 0;
}

ULONG fm_wb_sigmask(void) {
	return port ? 1UL << port->mp_SigBit : 0;
}

// Full path of a WBArg: the lock's name, plus the object's name unless
// the lock is the object itself (a drawer or disk icon). 0 if too long.
static int arg_path(const struct WBArg *a, char *out, LONG max) {
	if (!a->wa_Lock || !NameFromLock(a->wa_Lock, (STRPTR)out, max))
		return 0;
	if (a->wa_Name && a->wa_Name[0])
		return AddPart((STRPTR)out, (CONST_STRPTR)a->wa_Name, max) != 0;
	return 1;
}

int fm_wb_next_drop(WORD *x, WORD *y, UWORD *count, const char **paths,
		    UWORD *qual) {
	static char p[FM_MAX_PATH];
	struct AppMessage *am;
	LONG i;
	ULONG size, at;

	if (!port)
		return 0;
	while ((am = (struct AppMessage *)GetMsg(port))) {
		if (am->am_Type != AMTYPE_APPWINDOW || am->am_NumArgs <= 0) {
			ReplyMsg(&am->am_Message);
			continue;
		}
		size = 0;
		for (i = 0; i < am->am_NumArgs; i++)
			if (arg_path(&am->am_ArgList[i], p, sizeof(p)))
				size += strlen(p) + 1;
		if (got)
			FreeMem(got, got_size);
		got = 0;
		got_size = size ? size : 1;
		if (size)
			got = (char *)AllocMem(got_size, MEMF_PUBLIC);
		*count = 0;
		for (i = 0, at = 0; got && i < am->am_NumArgs; i++)
			if (arg_path(&am->am_ArgList[i], p, sizeof(p))) {
				ULONG l = strlen(p) + 1;
				if (at + l > size)
					break;
				memcpy(got + at, p, l);
				at += l;
				(*count)++;
			}
		*x = am->am_MouseX;
		*y = am->am_MouseY;
		*qual = fm_input_base ? PeekQualifier() : 0;
		ReplyMsg(&am->am_Message); // the locks are Workbench's again
		if (got && *count) {
			*paths = got;
			return 1;
		}
	}
	return 0;
}

#define lower fm_lower

// The name a Workbench window shows for drawer path: the last part, or
// the volume name for a volume ("Ram Disk:" -> "Ram Disk").
static void shown_name(const char *path, char *out) {
	int l = (int)strlen(path), k, n = 0;
	if (l && path[l - 1] == '/')
		l--;
	if (l && path[l - 1] == ':')
		l--;
	for (k = l; k > 0 && path[k - 1] != '/' && path[k - 1] != ':'; k--)
		;
	while (k < l && n < FM_MAX_NAME - 1)
		out[n++] = path[k++];
	out[n] = 0;
}

// The title starts with name, then ends or goes on with a space (3.x
// volume windows add "nn% full, ..." after it).
static int title_is(const char *title, const char *name) {
	if (!title || !name[0])
		return 0;
	while (*name && lower(*title) == lower(*name)) {
		title++;
		name++;
	}
	return !*name && (!*title || *title == ' ');
}

APTR fm_wb_window_at(WORD sx, WORD sy) {
	struct Layer *l;
	APTR w;

	if (!LayersBase || !mywin)
		return 0;
	Forbid();
	l = WhichLayer(&mywin->WScreen->LayerInfo, sx, sy);
	w = l ? (APTR)l->Window : 0;
	Permit();
	return w;
}

int fm_wb_drawer_at(WORD sx, WORD sy, char *out, const char **why) {
	static char name[FM_MAX_NAME];
	struct Layer *l;
	struct Window *w;
	struct Task *wbtask;
	struct List *drawers = 0;
	struct Node *n;
	const char *title;
	int found = 0;

	if (!WorkbenchBase || !LayersBase || !mywin)
		return 0;
	Forbid();
	l = WhichLayer(&mywin->WScreen->LayerInfo, sx, sy);
	w = l ? l->Window : 0;
	wbtask = FindTask((CONST_STRPTR)"Workbench");
	if (!w || w == mywin || !wbtask || !w->UserPort
	    || w->UserPort->mp_SigTask != wbtask) {
		Permit();
		return 0; // not a Workbench window
	}
	if (w->Flags & WFLG_BACKDROP) {
		Permit();
		*why = "the Workbench desktop is not a drawer";
		return -1;
	}
	title = (const char *)w->Title;
	{ // copy the title while the window surely exists
		static char t[80];
		int i;
		for (i = 0; title && title[i] && i < 79; i++)
			t[i] = title[i];
		t[i] = 0;
		title = t;
	}
	Permit();
	if (WorkbenchBase->lib_Version < 44) {
		*why = "drops into Workbench need Workbench 3.5 or later";
		return -1;
	}
	{
		struct TagItem tags[2];
		tags[0].ti_Tag = WBCTRLA_GetOpenDrawerList;
		tags[0].ti_Data = (ULONG)&drawers;
		tags[1].ti_Tag = TAG_DONE;
		if (!WorkbenchControlA(0, tags) || !drawers) {
			*why = "Workbench did not list its drawers";
			return -1;
		}
	}
	for (n = drawers->lh_Head; n->ln_Succ; n = n->ln_Succ) {
		shown_name(n->ln_Name, name);
		if (title_is(title, name)) {
			if (++found == 1) {
				int i;
				for (i = 0; n->ln_Name[i] && i < FM_MAX_PATH - 1; i++)
					out[i] = n->ln_Name[i];
				out[i] = 0;
			}
		}
	}
	{
		struct TagItem tags[2];
		tags[0].ti_Tag = WBCTRLA_FreeOpenDrawerList;
		tags[0].ti_Data = (ULONG)drawers;
		tags[1].ti_Tag = TAG_DONE;
		WorkbenchControlA(0, tags);
	}
	if (found == 1)
		return 1;
	*why = found ? "two open Workbench drawers have that name"
		     : "that Workbench window is no drawer";
	return -1;
}

int fm_wb_open_object(const char *path) {
	if (!WorkbenchBase || WorkbenchBase->lib_Version < 44)
		return 0;
	return OpenWorkbenchObjectA((STRPTR)path, 0) != 0;
}

// UpdateWorkbench(name, parentlock, action) - workbench.library LVO -30,
// public since 3.5 (no inline stub in this SDK).
static void update_wb(const char *name, BPTR parent, LONG action) {
	register struct Library *a6 __asm("a6") = WorkbenchBase;
	register const char *a0 __asm("a0") = name;
	register BPTR a1 __asm("a1") = parent;
	register LONG d0 __asm("d0") = action;
	__asm volatile("jsr -30(%%a6)"
		       : "+r"(d0), "+r"(a0), "+r"(a1)
		       : "r"(a6)
		       : "d1", "memory", "cc");
}

void fm_wb_notify(const char *path, int added) {
	static char dir[FM_MAX_PATH];
	int l = (int)strlen(path), k;
	BPTR lock;

	if (!WorkbenchBase || WorkbenchBase->lib_Version < 44 || l >= FM_MAX_PATH)
		return;
	for (k = l; k > 0 && path[k - 1] != '/' && path[k - 1] != ':'; k--)
		;
	if (k == l)
		return; // a volume or drawer path ending in ':' or '/'
	memcpy(dir, path, (unsigned long)k);
	dir[k] = 0;
	if (k > 1 && dir[k - 1] == '/')
		dir[k - 1] = 0;
	lock = Lock((CONST_STRPTR)dir, ACCESS_READ);
	if (!lock)
		return;
	{ // Workbench knows objects by name: "X.info" is the icon of "X"
		static char obj[FM_MAX_NAME + 8];
		int n = l - k;
		if (n > (int)sizeof(obj) - 1)
			n = sizeof(obj) - 1;
		memcpy(obj, path + k, (unsigned long)n);
		obj[n] = 0;
		if (n > 5 && obj[n - 5] == '.' && (obj[n - 4] | 32) == 'i'
		    && (obj[n - 3] | 32) == 'n' && (obj[n - 2] | 32) == 'f'
		    && (obj[n - 1] | 32) == 'o')
			obj[n - 5] = 0;
		update_wb(obj, lock, added ? UPDATEWB_ObjectAdded
					   : UPDATEWB_ObjectRemoved);
	}
	UnLock(lock);
}

int fm_wb_same_volume(const char *a, const char *b) {
	if (dos36()) {
		BPTR la = Lock((CONST_STRPTR)a, ACCESS_READ), lb;
		int same = 0;
		if (!la)
			return 0;
		lb = Lock((CONST_STRPTR)b, ACCESS_READ);
		if (lb) {
			LONG r = SameLock(la, lb);
			same = r == LOCK_SAME || r == LOCK_SAME_VOLUME;
			UnLock(lb);
		}
		UnLock(la);
		return same;
	}
	// 1.3: compare the names before ':' (an assign looks different:
	// treated as another volume, so the default is the safe copy)
	while (*a && *a != ':' && lower(*a) == lower(*b)) {
		a++;
		b++;
	}
	return *a == ':' && *b == ':';
}
