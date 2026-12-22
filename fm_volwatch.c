// fm_volwatch - follow-up volume checks after disk events. See fm_volwatch.h.
#include "support/gcc8_c_support.h"
#include "fm_volwatch.h"

#include <exec/ports.h>
#include <exec/io.h>
#include <devices/timer.h>
#include <proto/exec.h>
#include <inline/exec.h>

extern struct ExecBase *SysBase;

#define CHECKS 10        // follow-up checks after the last event ...
#define PERIOD 500000UL  // ... one every 0.5 s

static struct MsgPort port;  // built by hand: KS1.3 has no CreateMsgPort
static struct timerequest treq;
static BYTE sig = -1;
static UBYTE open_ok, pending; // device open; a request is out
static UBYTE left;             // checks still to come

int fm_volwatch_open(void) {
	if (open_ok)
		return 1;
	sig = AllocSignal(-1);
	if (sig < 0)
		return 0;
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
		return 0;
	}
	open_ok = 1;
	return 1;
}

void fm_volwatch_close(void) {
	if (!open_ok)
		return;
	if (pending) {
		AbortIO((struct IORequest *)&treq);
		WaitIO((struct IORequest *)&treq);
		pending = 0;
	}
	CloseDevice((struct IORequest *)&treq);
	FreeSignal(sig);
	sig = -1;
	open_ok = 0;
}

ULONG fm_volwatch_sigmask(void) {
	return open_ok ? 1UL << port.mp_SigBit : 0;
}

static void arm(void) {
	treq.tr_node.io_Command = TR_ADDREQUEST;
	treq.tr_time.tv_secs = 0;
	treq.tr_time.tv_micro = PERIOD;
	SendIO((struct IORequest *)&treq);
	pending = 1;
}

void fm_volwatch_event(void) {
	if (!open_ok)
		return;
	left = CHECKS; // restart the series from this event
	if (!pending)
		arm();
}

int fm_volwatch_due(void) {
	if (!open_ok || !pending || !CheckIO((struct IORequest *)&treq))
		return 0;
	WaitIO((struct IORequest *)&treq); // takes it off the port
	pending = 0;
	if (left) {
		left--;
		if (left)
			arm();
		return 1;
	}
	return 0;
}
