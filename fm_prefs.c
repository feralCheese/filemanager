// fm_prefs - settings kept between runs. See fm_prefs.h.
#include "support/gcc8_c_support.h"
#include "fm_prefs.h"
#include "fm_provider.h"
#include "fm_ops.h"

#include <exec/types.h>
#include <exec/execbase.h>
#include <proto/dos.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <inline/dos.h>
#include <inline/exec.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

#define KEY_COMPUTER "COMPUTER="
#define KEY_SPLIT "SPLIT="
#define KEY_TOOLBAR "TOOLBAR="
#define KEY_FOLDER "FOLDER="
static char computer[FM_MAX_NAME] = "Amiga";
static UWORD split_pm; // tree share of the width in 1/1000, 0 = default
static UBYTE toolbar_off; // the address toolbar was switched off
static int dirty;      // folder views / split changed since the last save

// Folder views, most recently changed first.
struct fview {
	char path[FM_MAX_PATH];
	UBYTE view, sort, rev, dirs;
};
static struct fview folders[FM_PREFS_FOLDERS];
static int nfolders;

static int new_dos(void) { return SysBase->LibNode.lib_Version >= 36; }

static int map_err(LONG e) {
	switch (e) {
	case ERROR_DISK_WRITE_PROTECTED: return FM_ERR_PROT;
	case ERROR_DISK_FULL:            return FM_ERR_FULL;
	case ERROR_OBJECT_NOT_FOUND:
	case ERROR_DIR_NOT_FOUND:
	case ERROR_DEVICE_NOT_MOUNTED:   return FM_ERR_NOTFOUND;
	default:                         return FM_ERR_IO;
	}
}

// Open quietly: no "Please insert volume" / "write protected" requesters.
static BPTR quiet_open(const char *name, LONG mode) {
	struct Process *me = (struct Process *)FindTask(0);
	APTR old = me->pr_WindowPtr;
	BPTR fh;
	me->pr_WindowPtr = (APTR)-1;
	fh = Open((STRPTR)name, mode);
	me->pr_WindowPtr = old;
	return fh;
}

// Printable characters only; leading/trailing spaces dropped.
static void set_name(const char *s, int len) {
	int i, n = 0;
	while (len > 0 && *s == ' ') {
		s++;
		len--;
	}
	while (len > 0 && s[len - 1] == ' ')
		len--;
	for (i = 0; i < len && n < FM_MAX_NAME - 1; i++)
		if ((UBYTE)s[i] >= 32 && (UBYTE)s[i] != 127)
			computer[n++] = s[i];
	if (n == 0) { // nothing usable: back to the default
		memcpy(computer, "Amiga", 6);
		return;
	}
	computer[n] = 0;
}

static int num(const char **p) { // decimal at *p, then past one ','
	int v = 0;
	while (**p >= '0' && **p <= '9')
		v = v * 10 + *(*p)++ - '0';
	if (**p == ',')
		(*p)++;
	return v;
}

static void parse_line(const char *l, int len) {
	int kc = (int)sizeof(KEY_COMPUTER) - 1, ks = (int)sizeof(KEY_SPLIT) - 1;
	int kf = (int)sizeof(KEY_FOLDER) - 1, kt = (int)sizeof(KEY_TOOLBAR) - 1;
	if (len >= kt && !strncmp(l, KEY_TOOLBAR, kt)) {
		const char *p = l + kt;
		toolbar_off = (UBYTE)(num(&p) == 0);
	} else if (len >= kc && !strncmp(l, KEY_COMPUTER, kc)) {
		set_name(l + kc, len - kc);
	} else if (len >= ks && !strncmp(l, KEY_SPLIT, ks)) {
		const char *p = l + ks;
		int v = num(&p);
		split_pm = (UWORD)(v >= 100 && v <= 900 ? v : 0);
	} else if (len > kf && !strncmp(l, KEY_FOLDER, kf)
		   && nfolders < FM_PREFS_FOLDERS) {
		struct fview *f = &folders[nfolders];
		const char *p = l + kf;
		int n;
		f->view = (UBYTE)num(&p);
		f->sort = (UBYTE)num(&p);
		f->rev = (UBYTE)num(&p);
		f->dirs = (UBYTE)num(&p);
		n = len - (int)(p - l);
		if (n < 0 || n > FM_MAX_PATH - 1)
			return;
		memcpy(f->path, p, (unsigned long)n);
		f->path[n] = 0;
		nfolders++;
	}
}

// Line by line through a small buffer (the file grows with the folders).
static int read_file(const char *name) {
	static char buf[256], line[FM_MAX_PATH + 32];
	BPTR fh = quiet_open(name, MODE_OLDFILE);
	LONG got, i;
	int ll = 0;

	if (!fh)
		return 0;
	nfolders = 0;
	while ((got = Read(fh, buf, sizeof(buf))) > 0) {
		for (i = 0; i < got; i++) {
			if (buf[i] == '\n') {
				parse_line(line, ll);
				ll = 0;
			} else if (ll < (int)sizeof(line) - 1) {
				line[ll++] = buf[i];
			}
		}
	}
	if (ll)
		parse_line(line, ll);
	Close(fh);
	return 1;
}

void fm_prefs_load(void) {
	if (!DOSBase)
		return;
	// 2.0+: ENV: (this boot), else ENVARC: (kept); S: on 1.3, and on 2.0+
	// booted without ENVARC: (a bare floppy).
	if (new_dos() && (read_file("ENV:FileManager.prefs")
			  || read_file("ENVARC:FileManager.prefs")))
		return;
	read_file("S:FileManager.prefs");
}

const char *fm_prefs_computer_name(void) {
	return computer;
}

static int put_str(BPTR fh, const char *t) {
	LONG n = (LONG)strlen(t);
	return Write(fh, (APTR)t, n) == n;
}

static int put_num(BPTR fh, int v, char sep) {
	char b[8];
	int k = 7;
	b[k--] = 0;
	b[k--] = sep;
	do {
		b[k--] = (char)('0' + v % 10);
		v /= 10;
	} while (v && k >= 0);
	return put_str(fh, b + k + 1);
}

static int write_file(const char *name) {
	BPTR fh = quiet_open(name, MODE_NEWFILE);
	int ok, i, err;

	if (!fh)
		return map_err(IoErr());
	ok = put_str(fh, KEY_COMPUTER) && put_str(fh, computer)
	     && put_str(fh, "\n");
	if (ok && split_pm)
		ok = put_str(fh, KEY_SPLIT) && put_num(fh, split_pm, '\n');
	if (ok && toolbar_off) // absent means shown
		ok = put_str(fh, KEY_TOOLBAR) && put_num(fh, 0, '\n');
	for (i = 0; ok && i < nfolders; i++) {
		const struct fview *f = &folders[i];
		ok = put_str(fh, KEY_FOLDER) && put_num(fh, f->view, ',')
		     && put_num(fh, f->sort, ',') && put_num(fh, f->rev, ',')
		     && put_num(fh, f->dirs, ',') && put_str(fh, f->path)
		     && put_str(fh, "\n");
	}
	err = ok ? 0 : map_err(IoErr());
	Close(fh);
	return err;
}

// Write the settings where fm_prefs_load reads them.
static int save(void) {
	int err;
	if (!DOSBase)
		return FM_ERR_IO;
	dirty = 0;
	if (!new_dos())
		return write_file("S:FileManager.prefs");
	err = write_file("ENVARC:FileManager.prefs"); // kept across reboots
	if (err == FM_ERR_NOTFOUND) // no ENVARC: (booted from a bare floppy)
		return write_file("S:FileManager.prefs");
	write_file("ENV:FileManager.prefs");           // what this boot reads
	return err;
}

int fm_prefs_set_computer_name(const char *name) {
	set_name(name, (int)strlen(name));
	return save();
}

UWORD fm_prefs_split(void) {
	return split_pm;
}

int fm_prefs_toolbar(void) {
	return !toolbar_off;
}

void fm_prefs_set_toolbar(int on) {
	if (!on != toolbar_off) {
		toolbar_off = (UBYTE)!on;
		dirty = 1;
	}
}

void fm_prefs_set_split(UWORD pm) {
	if (pm != split_pm) {
		split_pm = pm;
		dirty = 1;
	}
}

static int find_folder(const char *path) {
	int i;
	for (i = 0; i < nfolders; i++)
		if (fm_path_same(folders[i].path, path))
			return i;
	return -1;
}

int fm_prefs_folder_get(const char *path, UBYTE *view, UBYTE *sort,
			UBYTE *rev, UBYTE *dirs) {
	int i = find_folder(path);
	if (i < 0)
		return 0;
	*view = folders[i].view;
	*sort = folders[i].sort;
	*rev = folders[i].rev;
	*dirs = folders[i].dirs;
	return 1;
}

void fm_prefs_folder_set(const char *path, UBYTE view, UBYTE sort, UBYTE rev,
			 UBYTE dirs) {
	struct fview f;
	int i = find_folder(path), l = (int)strlen(path);

	if (l > FM_MAX_PATH - 1)
		return;
	if (i < 0) // new: the least recently changed one makes room
		i = nfolders < FM_PREFS_FOLDERS ? nfolders++ : FM_PREFS_FOLDERS - 1;
	memcpy(f.path, path, (unsigned long)l + 1);
	f.view = view;
	f.sort = sort;
	f.rev = rev;
	f.dirs = dirs;
	for (; i > 0; i--) // to the front
		folders[i] = folders[i - 1];
	folders[0] = f;
	dirty = 1;
}

void fm_prefs_flush(void) {
	if (dirty)
		save();
}
