// fm_clip - file clipboard on clipboard.device (task 4.4). See fm_clip.h.
#include "support/gcc8_c_support.h"
#include "fm_sys.h"
#include "fm_clip.h"

#include <exec/types.h>
#include <exec/ports.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <devices/clipboard.h>
#include <inline/exec.h>

extern struct ExecBase *SysBase;

#define ID(a, b, c, d) (((ULONG)(a) << 24) | ((ULONG)(b) << 16) \
			| ((ULONG)(c) << 8) | (ULONG)(d))
#define ID_FORM ID('F', 'O', 'R', 'M')
#define ID_FMCB ID('F', 'M', 'C', 'B')
#define ID_HEAD ID('H', 'E', 'A', 'D')
#define ID_PROV ID('P', 'R', 'O', 'V')
#define ID_SDIR ID('S', 'D', 'I', 'R')
#define ID_ENTS ID('E', 'N', 'T', 'S')

#define INTERNAL_SIZE 4096

// ---- backends: clipboard.device unit 0, or an internal buffer ---------------

static struct MsgPort port;
static struct IOClipReq req;
static int dev_open;     // 1 = clipboard.device is open
static int dev_tried;
static int sig = -1;
static int use_internal; // current operation goes to the internal buffer
static int writing_ok;
static UBYTE internal[INTERNAL_SIZE];
static ULONG internal_len, pos; // fill level / stream position

int fm_clip_internal(void) {
	return use_internal;
}

// Set up a private reply port by hand (no amiga.lib CreatePort on hand).
static int open_device(void) {
	if (dev_open)
		return 1;
	if (dev_tried)
		return 0;
	dev_tried = 1;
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
	memset(&req, 0, sizeof(req));
	req.io_Message.mn_Node.ln_Type = NT_MESSAGE;
	req.io_Message.mn_ReplyPort = &port;
	req.io_Message.mn_Length = sizeof(req);
	{ // quietly: a boot disk without DEVS:clipboard.device just fails
		APTR old = fm_sys_quiet();
		LONG r = OpenDevice((CONST_STRPTR)"clipboard.device", PRIMARY_CLIP,
				    (struct IORequest *)&req, 0);
		fm_sys_loud(old);
		if (r != 0) {
			FreeSignal(sig);
			sig = -1;
			return 0;
		}
	}
	dev_open = 1;
	return 1;
}

void fm_clip_shutdown(void) {
	if (dev_open)
		CloseDevice((struct IORequest *)&req);
	dev_open = 0;
	if (sig >= 0)
		FreeSignal(sig);
	sig = -1;
}

static int put(const void *data, ULONG len) {
	if (use_internal) {
		if (internal_len + len > INTERNAL_SIZE)
			return FM_ERR_FULL;
		memcpy(internal + internal_len, data, len);
		internal_len += len;
		return 0;
	}
	req.io_Command = CMD_WRITE;
	req.io_Data = (STRPTR)data;
	req.io_Length = len;
	DoIO((struct IORequest *)&req); // io_Offset advances by itself
	return (req.io_Error || req.io_Actual != len) ? FM_ERR_IO : 0;
}

static int get(void *data, ULONG len) {
	if (use_internal) {
		if (pos + len > internal_len)
			return FM_ERR_IO;
		memcpy(data, internal + pos, len);
		pos += len;
		return 0;
	}
	req.io_Command = CMD_READ;
	req.io_Data = (STRPTR)data;
	req.io_Length = len;
	DoIO((struct IORequest *)&req);
	return (req.io_Error || req.io_Actual != len) ? FM_ERR_IO : 0;
}

static int put_long(ULONG v) {
	return put(&v, 4); // 68000 is big-endian, as IFF wants
}

static int put_word(UWORD v) {
	return put(&v, 2);
}

// A NUL-terminated string chunk, padded to an even length.
static int put_string_chunk(ULONG id, const char *s) {
	ULONG len = strlen(s) + 1;
	static const UBYTE zero = 0;
	int r = put_long(id) || put_long(len) || put(s, len);
	if (!r && (len & 1))
		r = put(&zero, 1);
	return r ? FM_ERR_IO : 0;
}

static ULONG string_chunk_size(const char *s) {
	ULONG len = strlen(s) + 1;
	return 8 + len + (len & 1);
}

static ULONG record_size(const char *name) {
	ULONG len = 4 + 4 + 1 + 1 + strlen(name);
	return len + (len & 1);
}

// ---- writing ------------------------------------------------------------------

static ULONG ents_size; // bytes of ENTS records still expected

// The FORM length must be known up front, so the caller passes the total
// size of the ENTS records (sum of record_size over the names).
int fm_clip_write_begin(const struct fm_clip_head *h, ULONG records) {
	ULONG form = 4 + (8 + 12) + string_chunk_size(h->provider)
		     + string_chunk_size(h->dir) + 8 + records;

	use_internal = !open_device();
	if (!use_internal) {
		req.io_Offset = 0;
		req.io_ClipID = 0;
		req.io_Error = 0;
	}
	internal_len = 0;
	writing_ok = 0;
	ents_size = records;
	if (use_internal && form + 8 > INTERNAL_SIZE)
		return FM_ERR_FULL;
	if (put_long(ID_FORM) || put_long(form) || put_long(ID_FMCB)
		|| put_long(ID_HEAD) || put_long(12) || put_word(1)
		|| put_word(h->op) || put_long(h->count) || put_long(h->bytes)
		|| put_string_chunk(ID_PROV, h->provider)
		|| put_string_chunk(ID_SDIR, h->dir)
		|| put_long(ID_ENTS) || put_long(records)) {
		if (!use_internal) { // device refused (e.g. no CLIPS:): fall back
			use_internal = 1;
			internal_len = 0;
			return fm_clip_write_begin(h, records);
		}
		return FM_ERR_IO;
	}
	writing_ok = 1;
	return 0;
}

ULONG fm_clip_record_size(const char *name) {
	return record_size(name);
}

int fm_clip_write_entry(const struct fm_clip_entry *e) {
	UBYTE n = (UBYTE)strlen(e->name), flags = e->is_dir ? 1 : 0;
	static const UBYTE zero = 0;
	if (!writing_ok)
		return FM_ERR_IO;
	if (put_long(e->prot) || put_long(e->size) || put(&flags, 1)
		|| put(&n, 1) || put(e->name, n)
		|| (((10 + n) & 1) && put(&zero, 1)))
		return FM_ERR_IO;
	return 0;
}

int fm_clip_write_end(void) {
	if (!writing_ok)
		return FM_ERR_IO;
	writing_ok = 0;
	if (!use_internal) {
		req.io_Command = CMD_UPDATE; // tells the device the clip is done
		DoIO((struct IORequest *)&req);
		if (req.io_Error)
			return FM_ERR_IO;
	}
	return 0;
}

// ---- reading ------------------------------------------------------------------

static ULONG left_in_ents;

// Read a whole string chunk body of len bytes into out (max bytes).
static int get_string(char *out, ULONG len, ULONG max) {
	ULONG i;
	for (i = 0; i < len; i++) {
		char c;
		if (get(&c, 1))
			return FM_ERR_IO;
		if (i < max - 1)
			out[i] = c;
	}
	out[len < max ? len : max - 1] = 0;
	if (len & 1) {
		char pad;
		return get(&pad, 1);
	}
	return 0;
}

int fm_clip_read_begin(struct fm_clip_head *h) {
	ULONG v[3], id, len;
	UWORD w[2];

	// The internal buffer is the source only if it was the last target.
	if (!use_internal && !open_device())
		use_internal = 1;
	pos = 0;
	if (!use_internal) {
		req.io_Offset = 0;
		req.io_ClipID = 0;
		req.io_Error = 0;
	}
	memset(h, 0, sizeof(*h));
	if (get(v, 12) || v[0] != ID_FORM || v[2] != ID_FMCB)
		return FM_ERR_NOTFOUND;
	for (;;) { // HEAD, PROV, SDIR, then ENTS (ours, so in this order)
		if (get(&id, 4) || get(&len, 4))
			return FM_ERR_NOTFOUND;
		if (id == ID_HEAD && len == 12) {
			if (get(w, 4) || get(&h->count, 4) || get(&h->bytes, 4))
				return FM_ERR_IO;
			h->op = w[1];
		} else if (id == ID_PROV) {
			if (get_string(h->provider, len, sizeof(h->provider)))
				return FM_ERR_IO;
		} else if (id == ID_SDIR) {
			if (get_string(h->dir, len, sizeof(h->dir)))
				return FM_ERR_IO;
		} else if (id == ID_ENTS) {
			left_in_ents = len;
			return h->count ? 0 : FM_ERR_NOTFOUND;
		} else
			return FM_ERR_NOTFOUND;
	}
}

int fm_clip_read_entry(struct fm_clip_entry *e) {
	UBYTE flags, n;
	ULONG rs;
	if (get(&e->prot, 4) || get(&e->size, 4) || get(&flags, 1)
		|| get(&n, 1))
		return FM_ERR_IO;
	if (n >= FM_MAX_NAME)
		return FM_ERR_IO;
	if (get(e->name, n))
		return FM_ERR_IO;
	e->name[n] = 0;
	e->is_dir = flags & 1;
	if ((10 + n) & 1) {
		UBYTE pad;
		if (get(&pad, 1))
			return FM_ERR_IO;
	}
	rs = record_size(e->name);
	left_in_ents = left_in_ents > rs ? left_in_ents - rs : 0;
	return 0;
}

void fm_clip_read_end(void) {
	// clipboard.device only lets go of the clip once it has been read past
	// its end, so drain whatever is left.
	if (!use_internal && dev_open) {
		UBYTE junk[64];
		do {
			req.io_Command = CMD_READ;
			req.io_Data = (STRPTR)junk;
			req.io_Length = sizeof(junk);
			DoIO((struct IORequest *)&req);
		} while (req.io_Actual && !req.io_Error);
	}
}

void fm_clip_clear(void) {
	struct fm_clip_head h;
	memset(&h, 0, sizeof(h));
	if (fm_clip_write_begin(&h, 0) == 0)
		fm_clip_write_end();
}
