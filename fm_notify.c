// fm_notify - follow changes other programs make to the drawer shown.
// See fm_notify.h.
//
// One port, built by hand (KS1.3 has no CreateMsgPort; this module is only
// used on V36+ but builds for every target), receives both the
// NotifyMessages and the debounce timer's request. A change starts the
// 0.5 s timer if it is not running, else marks the period `recent`; when
// the timer comes back after a period with a change in it, it runs once
// more, and only a quiet period reports the change - once.
#include "support/gcc8_c_support.h"
#include "fm_notify.h"
#include "fm_provider.h"
#include "fm_ops.h" // fm_path_same

#include <exec/ports.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <devices/timer.h>
#include <dos/dosextens.h>
#include <dos/notify.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <inline/exec.h>
#include <inline/dos.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

#define PERIOD 500000UL // quiet time before a re-read

static struct MsgPort port;
static struct timerequest treq;
static struct NotifyRequest nreq;
static BYTE sig = -1;
static UBYTE open_ok, timer_out, active;
static UBYTE changed, recent;
// Allocated by fm_notify_open (2.0+ only: nothing on the baseline).
static char *watched;  // what the request is for (nr_Name), FM_MAX_PATH
static char *location; // the location asked for, FM_MAX_PATH

int fm_notify_open(void) {
	if (open_ok)
		return 1;
	if (!DOSBase || DOSBase->dl_lib.lib_Version < 36)
		return 0; // no file notification before 2.0
	watched = (char *)AllocMem(2 * FM_MAX_PATH, MEMF_PUBLIC | MEMF_CLEAR);
	if (!watched)
		return 0;
	location = watched + FM_MAX_PATH;
	sig = AllocSignal(-1);
	if (sig < 0) {
		FreeMem(watched, 2 * FM_MAX_PATH);
		watched = 0;
		return 0;
	}
	memset(&port, 0, sizeof(port));
	port.mp_Node.ln_Type = NT_MSGPORT;
	port.mp_Flags = PA_SIGNAL;
	port.mp_SigBit = (UBYTE)sig;
	port.mp_SigTask = FindTask(0);
	port.mp_MsgList.lh_Head = (struct Node *)&port.mp_MsgList.lh_Tail;
	port.mp_MsgList.lh_Tail = 0;
	port.mp_MsgList.lh_TailPred = (struct Node *)&port.mp_MsgList.lh_Head;
	memset(&treq, 0, sizeof(treq));
	treq.tr_node.io_Message.mn_Node.ln_Type = NT_MESSAGE;
	treq.tr_node.io_Message.mn_ReplyPort = &port;
	treq.tr_node.io_Message.mn_Length = sizeof(treq);
	if (OpenDevice((CONST_STRPTR)"timer.device", UNIT_VBLANK,
		       (struct IORequest *)&treq, 0) != 0) {
		FreeSignal(sig);
		sig = -1;
		FreeMem(watched, 2 * FM_MAX_PATH);
		watched = 0;
		return 0;
	}
	open_ok = 1;
	return 1;
}

// Reply every message waiting; returns 1 if a notification was among
// them. The timer's own request is taken off too: *back set, timer_out
// cleared.
static int drain(int *back) {
	struct Message *m;
	int any = 0;
	while ((m = GetMsg(&port)) != 0) {
		if (m == &treq.tr_node.io_Message) {
			timer_out = 0;
			if (back)
				*back = 1;
		} else {
			ReplyMsg(m);
			any = 1;
		}
	}
	return any;
}

static void arm(void) {
	treq.tr_node.io_Command = TR_ADDREQUEST;
	treq.tr_time.tv_secs = 0;
	treq.tr_time.tv_micro = PERIOD;
	SendIO((struct IORequest *)&treq);
	timer_out = 1;
}

static void stop(void) {
	if (active) {
		EndNotify(&nreq);
		active = 0;
	}
	drain(0); // messages sent before EndNotify still need a reply
	changed = recent = 0;
	watched[0] = 0;
}

void fm_notify_close(void) {
	if (!open_ok)
		return;
	stop();
	if (timer_out) {
		AbortIO((struct IORequest *)&treq);
		WaitIO((struct IORequest *)&treq);
		timer_out = 0;
	}
	drain(0);
	CloseDevice((struct IORequest *)&treq);
	FreeSignal(sig);
	sig = -1;
	FreeMem(watched, 2 * FM_MAX_PATH);
	watched = location = 0;
	open_ok = 0;
}

ULONG fm_notify_sigmask(void) {
	return open_ok ? 1UL << port.mp_SigBit : 0;
}

// What to watch for location: inside an archive ("Work:a.lha/dir") the
// archive file itself, else the drawer.
static void target_of(const char *loc, char *out) {
	int i, k;
	for (i = 0; loc[i] && i < FM_MAX_PATH - 1; i++) {
		if (loc[i] != '/')
			continue;
		for (k = 0; k < i; k++)
			out[k] = loc[k];
		out[k] = 0;
		if (fm_provider_browsable(out))
			return; // the first archive on the way
	}
	for (k = 0; loc[k] && k < FM_MAX_PATH - 1; k++)
		out[k] = loc[k];
	out[k] = 0;
}

void fm_notify_watch(const char *path) {
	static char t[FM_MAX_PATH];
	int i;
	if (!open_ok)
		return;
	if (fm_path_same(path, location) && (active || !path[0]))
		return; // already watching it
	for (i = 0; i < FM_MAX_PATH - 1 && path[i]; i++)
		location[i] = path[i];
	location[i] = 0;
	stop();
	if (!path[0])
		return; // the computer root: volumes come and go by disk events
	target_of(path, t);
	for (i = 0; i < FM_MAX_PATH - 1 && t[i]; i++)
		watched[i] = t[i];
	watched[i] = 0;
	memset(&nreq, 0, sizeof(nreq));
	nreq.nr_Name = (STRPTR)watched;
	nreq.nr_Flags = NRF_SEND_MESSAGE;
	nreq.nr_stuff.nr_Msg.nr_Port = &port;
	active = StartNotify(&nreq) ? 1 : 0; // 0: this file system cannot
}

int fm_notify_due(void) {
	int back = 0, any;
	if (!open_ok)
		return 0;
	any = drain(&back);
	if (any)
		changed = 1;
	if (back) { // a period is over
		if (recent || any) { // not quiet yet: one more
			recent = 0;
			arm();
		} else if (changed) {
			changed = 0;
			return 1;
		}
	} else if (any) {
		if (timer_out)
			recent = 1;
		else
			arm();
	}
	return 0;
}

void fm_notify_drop(void) {
	if (!open_ok)
		return;
	drain(0);
	changed = recent = 0;
}
