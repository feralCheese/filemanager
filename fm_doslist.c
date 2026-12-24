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
#include <dos/filehandler.h>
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


// ---- drive kinds (change drive-icons) ----------------------------------------
// A device node's dn_Startup is usually a FileSysStartupMsg (device driver,
// unit, DosEnvec with the DosType), but some handlers keep a number or a
// string there: every pointer is checked before it is followed (RAM that
// exec knows, or ROM, where built-in names may live) and the message must
// look sane. Names are matched without case; the tables are the place to
// add a newly seen driver or file system.

struct drive_info {
	char name[FM_DEV_NAME]; // the drive, "DF0"
	char dev[32];           // device driver, "trackdisk.device", or ""
	ULONG unit;
	ULONG dostype;          // 0 when not known
	char handler[32];       // handler file, "L:CDFileSystem", or ""
};

static int lc(int c) {
	return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

static int same_ci(const char *a, const char *b) {
	while (*a && lc(*a) == lc(*b)) {
		a++;
		b++;
	}
	return !*a && !*b;
}

static int has_ci(const char *hay, const char *needle) {
	for (; *hay; hay++) {
		int i = 0;
		while (needle[i] && lc(hay[i]) == lc(needle[i]))
			i++;
		if (!needle[i])
			return 1;
	}
	return 0;
}

static int readable(ULONG a) {
	if (!a || (a & 1))
		return 0;
	if (a >= 0xE00000UL && a < 0x1000000UL) // ROM (and extended ROM)
		return 1;
	return TypeOfMem((APTR)a) != 0;
}

// A BSTR into out if it is readable, 1..max-1 printable characters.
static int bstr_ok(BPTR b, char *out, int max) {
	const UBYTE *p = (const UBYTE *)addr_of(b);
	int len, i;
	out[0] = 0;
	if (!readable((ULONG)p))
		return 0;
	len = p[0];
	if (len > 1 && p[len] == 0) // C-built BSTRs often count their NUL
		len--;
	if (len < 1 || len > max - 1)
		return 0;
	for (i = 0; i < len; i++) {
		if (p[1 + i] < 32 || p[1 + i] > 126)
			return 0;
		out[i] = (char)p[1 + i];
	}
	out[len] = 0;
	return 1;
}

// Called under Forbid with a device node.
static void drive_info_of(struct DosList *d, struct drive_info *di) {
	struct DeviceNode *dn = (struct DeviceNode *)d;
	ULONG st = (ULONG)dn->dn_Startup;

	di->dev[0] = di->handler[0] = 0;
	di->unit = di->dostype = 0;
	copy_bstr(d->dol_Name, di->name, FM_DEV_NAME);
	bstr_ok(dn->dn_Handler, di->handler, (int)sizeof(di->handler));
	if (st > 0x400 && readable(st << 2)) { // not a small number
		struct FileSysStartupMsg *fs =
			(struct FileSysStartupMsg *)addr_of((BPTR)st);
		if (bstr_ok(fs->fssm_Device, di->dev, (int)sizeof(di->dev))) {
			ULONG *env = (ULONG *)addr_of(fs->fssm_Environ);
			di->unit = fs->fssm_Unit;
			if (readable((ULONG)env) && env[DE_TABLESIZE] >= DE_DOSTYPE
			    && env[DE_TABLESIZE] < 64)
				di->dostype = env[DE_DOSTYPE];
		} else
			di->dev[0] = 0; // a string or a number, not a message
	}
}

static const char *const floppy_devs[] = {
	"trackdisk.device", "mfm.device", "diskspare.device", 0
};
static const char *const cd_devs[] = { "cd.device", "cdtv.device", 0 };
// Network file systems, and emulators' host folders: WinUAE, FS-UAE and
// Amiberry mount them with the "uaefs" handler (hardfiles have none).
static const char *const net_handlers[] = {
	"uaefs", "smbfs", "smb-handler", "nfs", "ftp", "netfs", "samba", 0
};

static int in_list(const char *s, const char *const *list, int sub) {
	int i;
	for (i = 0; list[i]; i++)
		if (sub ? has_ci(s, list[i]) : same_ci(s, list[i]))
			return 1;
	return 0;
}

static int classify(const struct drive_info *di) {
	ULONG t3 = di->dostype >> 8;
	if (same_ci(di->name, "RAM") || same_ci(di->dev, "ramdrive.device"))
		return FM_DRIVE_RAM;
	if (in_list(di->dev, floppy_devs, 0))
		return FM_DRIVE_FLOPPY;
	if (!di->dev[0] && (di->name[0] == 'D' || di->name[0] == 'd')
	    && (di->name[1] == 'F' || di->name[1] == 'f')
	    && di->name[2] >= '0' && di->name[2] <= '3' && !di->name[3])
		return FM_DRIVE_FLOPPY;
	if (t3 == 0x434430UL /* CD0x */ || t3 == 0x434446UL /* CDFx */
	    || t3 == 0x554446UL /* UDFx */ || has_ci(di->handler, "cd")
	    || in_list(di->dev, cd_devs, 0))
		return FM_DRIVE_CD;
	if (in_list(di->handler, net_handlers, 1))
		return FM_DRIVE_NET;
	return FM_DRIVE_HD;
}

int fm_doslist_drive_kind(const char *dev) {
	struct drive_info di;
	BPTR p;
	int guard = 0, kind = -1;

	if (!DOSBase || !dev || !dev[0])
		return FM_DRIVE_HD;
	Forbid();
	if (fm_doslist_find()) {
		p = (BPTR)(head_addr >> 2);
		while (p && guard++ < DOSLIST_MAX_NODES && kind < 0) {
			struct DosList *d = (struct DosList *)addr_of(p);
			char nm[FM_DEV_NAME];
			if (d->dol_Type == FM_DOSL_DEVICE
			    && copy_bstr(d->dol_Name, nm, FM_DEV_NAME) > 0
			    && same_ci(nm, dev)) {
				drive_info_of(d, &di);
				kind = classify(&di);
			}
			p = d->dol_Next;
		}
	}
	Permit();
	return kind < 0 ? FM_DRIVE_HD : kind;
}

#ifdef FM_REPORT
static void con_hex(BPTR out, ULONG v) {
	char h[9];
	int i;
	for (i = 7; i >= 0; i--, v >>= 4)
		h[i] = "0123456789ABCDEF"[v & 15];
	h[8] = 0;
	con_str(out, h);
}

void fm_doslist_report_drives(void) {
	static struct drive_info di[24];
	static const char *const kn[] = { "hd", "floppy", "ram", "cd", "net" };
	BPTR p, out;
	int n = 0, i, guard = 0;

	if (!DOSBase || !(out = Output()))
		return;
	Forbid(); // collect first: no Write() under Forbid
	if (fm_doslist_find()) {
		p = (BPTR)(head_addr >> 2);
		while (p && guard++ < DOSLIST_MAX_NODES && n < 24) {
			struct DosList *d = (struct DosList *)addr_of(p);
			if (d->dol_Type == FM_DOSL_DEVICE)
				drive_info_of(d, &di[n++]);
			p = d->dol_Next;
		}
	}
	Permit();
	for (i = 0; i < n; i++) {
		con_str(out, "drive ");
		con_str(out, di[i].name);
		con_str(out, ": ");
		con_str(out, kn[classify(&di[i])]);
		con_str(out, " dev=");
		con_str(out, di[i].dev[0] ? di[i].dev : "-");
		con_str(out, " type=");
		con_hex(out, di[i].dostype);
		con_str(out, " hnd=");
		con_str(out, di[i].handler[0] ? di[i].handler : "-");
		con_str(out, "\n");
	}
}
#else
void fm_doslist_report_drives(void) {
}
#endif
