// fm_shell - "CLI Here" (open a CLI in a drawer). See fm_shell.h.
//
// KS1.3 has no SystemTags(); a CLI started through Execute() inherits the
// current directory of the calling process, and NewCLI in turn starts its
// new CLI there. So: CurrentDir(drawer), Execute("NewCLI CON:..."), then
// restore our own current directory. NewCLI returns at once; the new CLI
// runs on its own and outlives the file manager. On 2.0+ the command is
// NewShell (a disk or resident command; OS 3.2 has no NewCLI).
#include "support/gcc8_c_support.h"
#include "fm_shell.h"
#include "fm_provider.h"
#include "fm_ops.h"
#include "fm_sys.h"

#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <proto/dos.h>
#include <inline/dos.h>

#define MAX_VOLUMES 12

static LONG last_ioerr;
static const char *why = "";

LONG fm_shell_last_ioerr(void) {
	return last_ioerr;
}

const char *fm_shell_why(void) {
	return why;
}

// KS1.x implements Execute() with C:Run; dos.library 36+ (2.0) does not.
static int needs_run(void) {
	return ((struct Library *)DOSBase)->lib_Version < 36;
}

static int exists(const char *path) {
	BPTR l = Lock((CONST_STRPTR)path, ACCESS_READ);
	if (!l)
		return 0;
	UnLock(l);
	return 1;
}

// Programs and CLIs need a real drawer: only locations whose provider has
// FM_ATTR_NATIVE (not the inside of an archive).
static int native(const char *dir) {
	const struct fm_provider_ops *p = fm_provider_for_path(dir);
	if (p && (p->attributes & FM_ATTR_NATIVE))
		return 1;
	why = "not a disk drawer (copy it out of the archive first)";
	return 0;
}

// NewCLI is a disk command on KS1.3: C: first, then c/NewCLI on each
// mounted volume (covers a boot disk without it, e.g. our test floppy).
static int find_newcli(char *out) {
	static char vname[MAX_VOLUMES][FM_MAX_NAME];
	static char vdev[MAX_VOLUMES][FM_MAX_DEV];
	int n, i;

	if (exists("C:NewCLI")) {
		memcpy(out, "C:NewCLI", 9);
		return 1;
	}
	n = fm_provider_roots(vname, vdev, MAX_VOLUMES);
	for (i = 0; i < n; i++) {
		int l = 0;
		const char *v = vname[i];
		while (*v && l < FM_MAX_PATH - 12)
			out[l++] = *v++;
		memcpy(out + l, ":c/NewCLI", 10);
		if (exists(out))
			return 1;
	}
	return 0;
}

int fm_shell_cli_here(const char *dir) {
	static char newcli[FM_MAX_PATH], cmd[FM_MAX_PATH + 48];
	BPTR lock, old, nil;
	int ok, n = 0, i;

	// Only real drawers have a current directory to give a CLI.
	last_ioerr = 0;
	if (!native(dir))
		return FM_ERR_NOTSUP;
	// KS1.x implements Execute() with the Run command: without C:Run it
	// fails ("object not found"). Every Workbench boot disk has it.
	if (needs_run() && !exists("C:Run")) {
		why = "C:Run is missing (boot from a Workbench disk)";
		return FM_ERR_NOTFOUND;
	}
	if (!needs_run()) {
		// 2.0+: NewShell, which Execute()'s shell finds as a disk or
		// resident command. (OS 3.2 has no C:NewCLI: searching for it
		// failed there.)
		memcpy(newcli, "NewShell", 9);
	} else if (!find_newcli(newcli)) {
		why = "NewCLI not found in C: or on any volume";
		return FM_ERR_NOTFOUND;
	}
	lock = Lock((CONST_STRPTR)dir, ACCESS_READ);
	if (!lock) {
		why = "drawer not found";
		return FM_ERR_NOTFOUND;
	}

	// <newcli> CON:0/20/640/150/CLI  (no '/' allowed in the title). Quote
	// the command only if it has a space ("RAM DISK:c/NewCLI").
	{
		int q = 0;
		for (i = 0; newcli[i]; i++)
			if (newcli[i] == ' ')
				q = 1;
		if (q)
			cmd[n++] = '"';
		for (i = 0; newcli[i]; i++)
			cmd[n++] = newcli[i];
		if (q)
			cmd[n++] = '"';
	}
	memcpy(cmd + n, " CON:0/20/640/150/CLI", 22);

	nil = Open((CONST_STRPTR)"NIL:", MODE_NEWFILE); // no console needed
	old = CurrentDir(lock);
	ok = Execute((CONST_STRPTR)cmd, 0, nil);
	last_ioerr = ok ? 0 : IoErr();
	why = ok ? "" : "could not start a new CLI";
	CurrentDir(old);
	UnLock(lock);
	if (nil)
		Close(nil);
	return ok ? 0 : FM_ERR_IO;
}

// Run cmdline asynchronously ("Run <cmdline>") with dir as its current
// directory. Same KS1.x rule as above: Execute() needs C:Run.
int fm_shell_run(const char *dir, const char *cmdline) {
	static char cmd[2 * FM_MAX_PATH + 16];
	BPTR lock, old, nil;
	int ok, n;

	last_ioerr = 0;
	if (!native(dir))
		return FM_ERR_NOTSUP;
	if (needs_run() && !exists("C:Run")) {
		why = "C:Run is missing (boot from a Workbench disk)";
		return FM_ERR_NOTFOUND;
	}
	lock = Lock((CONST_STRPTR)dir, ACCESS_READ);
	if (!lock) {
		why = "drawer not found";
		return FM_ERR_NOTFOUND;
	}
	memcpy(cmd, "Run ", 4);
	for (n = 4; *cmdline && n < (int)sizeof(cmd) - 1; n++)
		cmd[n] = *cmdline++;
	cmd[n] = 0;
	nil = Open((CONST_STRPTR)"NIL:", MODE_NEWFILE);
	old = CurrentDir(lock);
	ok = Execute((CONST_STRPTR)cmd, 0, nil); // Run returns at once
	last_ioerr = ok ? 0 : IoErr();
	CurrentDir(old);
	UnLock(lock);
	if (nil)
		Close(nil);
	why = ok ? "" : "could not start it";
	return ok ? 0 : FM_ERR_IO;
}
