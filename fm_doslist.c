// fm_doslist - AmigaDOS volume enumeration from the DosList (task 2.1).
//
// Kickstart 1.3 (V34) has no LockDosList(); the documented 1.3-era way is
// DOSBase->dl_Root -> rn_Info (BPTR DosInfo) -> di_DevInfo (BPTR head),
// walked under Forbid(). All link/name fields are BPTR/BSTR (byte address
// >> 2, 0 = NULL); names are BCPL strings [len][chars].
//
// Do not assume DOS structures live in chip RAM: on an A500 with trapdoor
// "slow" RAM ($C00000) dos.library allocates them there. Never read words
// or longwords through an odd address (68000 address error).
#include "support/gcc8_c_support.h"
#include "fm_doslist.h"
#include "fm_sys.h"

#include <exec/types.h>
#include <exec/execbase.h>
#include <string.h>
#include <proto/dos.h>
#include <dos/dosextens.h>
#include <inline/dos.h>
#include <inline/exec.h>

extern struct ExecBase *SysBase;

#define DOSLIST_MAX_NODES 64 // guard against a corrupt (cyclic) list

// Byte address of the first DosList node, as of the last fm_doslist_find().
// Never kept across walks: a volume is linked in at the head when a disk
// is mounted, and the old head may be freed when one is removed.
static ULONG head_addr = 0;

// BPTR/BSTR (byte address >> 2) to byte address; 0 stays 0.
static ULONG addr_of(BPTR bp) {
	return ((ULONG)bp) << 2;
}

int fm_doslist_find(void) {
	struct RootNode *root;
	struct DosInfo *info;

	head_addr = 0;
	if (!DOSBase)
		return 0;
	root = DOSBase->dl_Root;
	if (!root || ((ULONG)root & 1))
		return 0;
	info = (struct DosInfo *)addr_of(root->rn_Info);
	if (!info)
		return 0;
	head_addr = addr_of(info->di_DevInfo);
	return head_addr != 0;
}

LONG fm_doslist_head_offset(void) {
	return (LONG)head_addr;
}

// Copy a BSTR name into out (NUL-terminated), stripping a trailing ':'.
// Returns the length, 0 when absent/empty.
static int copy_bstr(BSTR name, char *out, int max) {
	const UBYTE *p = (const UBYTE *)addr_of(name);
	int len, i;

	if (!p)
		return 0;
	len = p[0];
	if (len > 0 && p[len] == ':')
		len--;
	if (len > max - 1)
		len = max - 1;
	for (i = 0; i < len; i++)
		out[i] = (char)p[1 + i];
	out[len] = 0;
	return len;
}

// Walk the list under Forbid(), filling kind[]/path[] with "NAME:" for
// device, assign and volume nodes. Duplicate names are merged.
int fm_doslist_enumerate(UBYTE kind[], char path[][FM_MAX_PATH], int max) {
	int count = 0;
	int guard = 0;
	BPTR p;

	if (!DOSBase)
		return FM_ERR_NOMEM;
	Forbid();
	if (!fm_doslist_find()) {
		Permit();
		return 0;
	}
	p = (BPTR)(head_addr >> 2);
	while (p != 0 && count < max && guard++ < DOSLIST_MAX_NODES) {
		struct DosList *node = (struct DosList *)addr_of(p);
		LONG t = node->dol_Type;

		if (t == FM_DOSL_DEVICE || t == FM_DOSL_ASSIGN
			|| t == FM_DOSL_VOLUME) {
			char nm[FM_MAX_PATH];
			int len = copy_bstr(node->dol_Name, nm, FM_MAX_PATH - 1);
			int j, dup = 0;

			if (len > 0) {
				nm[len++] = ':';
				nm[len] = 0;
				for (j = 0; j < count; j++)
					if (strncmp(path[j], nm,
						(unsigned long)len + 1) == 0)
						dup = 1;
				if (!dup) {
					for (j = 0; j <= len; j++)
						path[count][j] = nm[j];
					kind[count] = (UBYTE)t;
					count++;
				}
			}
		}
		p = node->dol_Next;
	}
	Permit();
	return count;
}

// ---- console report (task verification) -----------------------------------

static void con_str(BPTR out, const char *s) {
	Write(out, (STRPTR)s, (unsigned long)strlen(s));
}

void fm_doslist_report_console(void) {
	// Static, not stack: 24 * FM_MAX_PATH would eat most of a 4K CLI stack.
	static UBYTE kind[24];
	static char path[24][FM_MAX_PATH];
	int n, i;
	BPTR out;

	if (!DOSBase || !(out = Output()))
		return;
	n = fm_doslist_enumerate(kind, path, 24);
	if (n < 0) {
		con_str(out, "task2.1: enumerate failed\n");
		return;
	}
	if (n == 0) {
		con_str(out, "task2.1: no volumes found\n");
		return;
	}
	{
		char hdr[16];
		int k = 0;
		con_str(out, "task2.1: ");
		if (n >= 10)
			hdr[k++] = (char)('0' + n / 10);
		hdr[k++] = (char)('0' + n % 10);
		hdr[k++] = ':';
		hdr[k] = 0;
		con_str(out, hdr);
	}
	for (i = 0; i < n; i++) {
		static const char tag[3] = { 'D', 'A', 'V' };
		char t[4] = { ' ', tag[kind[i] < 3 ? kind[i] : 0], '=', 0 };
		con_str(out, t);
		con_str(out, path[i]);
	}
	con_str(out, "\n");
}

// ---- mounted volumes (tree roots, task 3.2) ---------------------------------

int fm_doslist_volumes(char name[][FM_MAX_NAME], char dev[][FM_DEV_NAME],
		       int max) {
	int count = 0, guard = 0;
	BPTR p;

	if (!DOSBase)
		return FM_ERR_NOMEM;
	Forbid();
	if (!fm_doslist_find()) {
		Permit();
		return 0;
	}
	p = (BPTR)(head_addr >> 2);
	while (p != 0 && count < max && guard++ < DOSLIST_MAX_NODES) {
		struct DosList *v = (struct DosList *)addr_of(p);

		// A volume is mounted while its handler task is set; a volume
		// whose disk was removed stays listed with dol_Task == NULL.
		if (v->dol_Type == FM_DOSL_VOLUME && v->dol_Task
			&& copy_bstr(v->dol_Name, name[count], FM_MAX_NAME) > 0) {
			// The drive is the device node served by the same handler.
			BPTR q = (BPTR)(head_addr >> 2);
			int g = 0;
			dev[count][0] = 0;
			while (q != 0 && g++ < DOSLIST_MAX_NODES) {
				struct DosList *d = (struct DosList *)addr_of(q);
				if (d->dol_Type == FM_DOSL_DEVICE
					&& d->dol_Task == v->dol_Task) {
					copy_bstr(d->dol_Name, dev[count],
						  FM_DEV_NAME);
					break;
				}
				q = d->dol_Next;
			}
			count++;
		}
		p = v->dol_Next;
	}
	Permit();
	return count;
}

