// fm_assoc - file associations from .info icons (task 5.3). See fm_assoc.h.
//
// icon.library is in ROM from KS2.0 but a LIBS: file on KS1.3, so it is
// opened lazily and its absence is a normal outcome (FM_ASSOC_NOLIB).
#include "support/gcc8_c_support.h"
#include "fm_sys.h"
#include "fm_assoc.h"

#include <exec/types.h>
#include <workbench/workbench.h>
#include <proto/icon.h>
#include <inline/icon.h>
#include <inline/exec.h>
#include <dos/dosextens.h>

extern struct ExecBase *SysBase;
struct Library *IconBase;
static int tried;

void fm_assoc_shutdown(void) {
	if (IconBase)
		CloseLibrary(IconBase);
	IconBase = 0;
	tried = 0;
}

int fm_assoc_info(const char *path, char *tool, int max) {
	struct Process *me = (struct Process *)FindTask(0);
	APTR old = me->pr_WindowPtr;
	struct DiskObject *dob;
	int r = FM_ASSOC_NONE, n = 0;

	tool[0] = 0;
	me->pr_WindowPtr = (APTR)-1; // no "insert volume" requesters here
	if (!IconBase && !tried)
		IconBase = OpenLibrary((CONST_STRPTR)"icon.library", 0);
	// (a quiet failure does not count as the one try: Open may still ask
	// for the disk)
	dob = IconBase ? GetDiskObject((STRPTR)path) : 0;
	me->pr_WindowPtr = old;
	if (!IconBase)
		return FM_ASSOC_NOLIB;
	if (!dob)
		return FM_ASSOC_NONE;
	switch (dob->do_Type) {
	case WBTOOL:
		r = FM_ASSOC_TOOL;
		break;
	case WBPROJECT:
		r = FM_ASSOC_PROJECT;
		if (dob->do_DefaultTool) {
			const char *t = (const char *)dob->do_DefaultTool;
			while (*t && n < max - 1)
				tool[n++] = *t++;
			tool[n] = 0;
		}
		break;
	case WBDRAWER:
	case WBGARBAGE:
		r = FM_ASSOC_DRAWER;
		break;
	case WBDISK:
		r = FM_ASSOC_DISK;
		break;
	}
	FreeDiskObject(dob);
	return r;
}

char *fm_assoc_quote(const char *s, char *out, int max) {
	int n = 0, q = 0, i;
	for (i = 0; s[i]; i++)
		if (s[i] == ' ')
			q = 1;
	if (q && n < max - 1)
		out[n++] = '"';
	for (i = 0; s[i] && n < max - 2; i++)
		out[n++] = s[i];
	if (q && n < max - 1)
		out[n++] = '"';
	out[n] = 0;
	return out;
}

int fm_assoc_lookup(const char *path, char *cmd, int max) {
	struct DiskObject *dob;
	int r = FM_ASSOC_NONE, n = 0;
	char q[160];

	APTR old = fm_sys_quiet(); // no "insert volume" requesters
	if (!IconBase && !tried) {
		tried = 1;
		IconBase = OpenLibrary((CONST_STRPTR)"icon.library", 0);
	}
	dob = IconBase ? GetDiskObject((STRPTR)path) : 0; // reads <path>.info
	fm_sys_loud(old);
	if (!IconBase)
		return FM_ASSOC_NOLIB;
	if (!dob)
		return FM_ASSOC_NONE;
	fm_assoc_quote(path, q, sizeof(q));
	if (dob->do_Type == WBTOOL) {
		// A program: run it (Workbench would; from a CLI it gets no
		// WBStartup message, which 1.3-era tools generally accept).
		while (q[n] && n < max - 1) {
			cmd[n] = q[n];
			n++;
		}
		cmd[n] = 0;
		r = FM_ASSOC_TOOL;
	} else if (dob->do_Type == WBPROJECT && dob->do_DefaultTool
		   && dob->do_DefaultTool[0]) {
		// A project: its default tool opens it.
		const char *t = (const char *)dob->do_DefaultTool;
		int i;
		while (*t && n < max - 2)
			cmd[n++] = *t++;
		cmd[n++] = ' ';
		for (i = 0; q[i] && n < max - 1; i++)
			cmd[n++] = q[i];
		cmd[n] = 0;
		r = FM_ASSOC_PROJECT;
	} else if (dob->do_Type == WBDRAWER || dob->do_Type == WBGARBAGE) {
		r = FM_ASSOC_DRAWER;
	} else if (dob->do_Type == WBDISK) {
		r = FM_ASSOC_DISK;
	}
	FreeDiskObject(dob);
	return r;
}
