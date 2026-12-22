// fm_ops - provider-neutral file operations (task 2.3). See fm_ops.h.
//
// Tree walks reuse two static path buffers (append a name, recurse, cut it
// off again) so recursion costs only a small stack frame per level; the
// depth is bounded by the providers' open-directory tables.
#include "support/gcc8_c_support.h"
#include "fm_str.h"
#include "fm_ops.h"
#include "fm_sys.h"

static UBYTE *copy_buf;              // FM_OPS_BUFSIZE, from FM_POOL_SCRATCH
static char src_buf[FM_MAX_PATH];    // current source path during a walk
static char dst_buf[FM_MAX_PATH];    // current destination path
static char failed_item[FM_MAX_PATH];

int fm_ops_init(void) {
	if (!copy_buf)
		copy_buf = (UBYTE *)fm_pool_alloc(FM_POOL_SCRATCH, FM_OPS_BUFSIZE);
	return copy_buf != 0;
}

const char *fm_op_failed_item(void) {
	return failed_item;
}

static void copy_str(char *out, const char *in) {
	int i = 0;
	while (in[i] && i < FM_MAX_PATH - 1) {
		out[i] = in[i];
		i++;
	}
	out[i] = 0;
}

static int set_path(char *buf, const char *path) {
	if (strlen(path) >= FM_MAX_PATH)
		return FM_ERR_NOMEM;
	copy_str(buf, path);
	return 0;
}

int fm_path_join(char *out, const char *dir, const char *name) {
	int dl = (int)strlen(dir), nl = (int)strlen(name), sep;

	sep = dl > 0 && dir[dl - 1] != ':' && dir[dl - 1] != '/';
	if (dl + sep + nl >= FM_MAX_PATH)
		return FM_ERR_NOMEM;
	if (out != dir)
		copy_str(out, dir);
	if (sep)
		out[dl++] = '/';
	copy_str(out + dl, name);
	return 0;
}

// Append name to buf in place; returns the old length to restore, or -1.
static int push(char *buf, const char *name) {
	int len = (int)strlen(buf);
	return fm_path_join(buf, buf, name) ? -1 : len;
}

static void pop(char *buf, int len) {
	buf[len] = 0;
}

static int fail_at(const char *path, int err) {
	copy_str(failed_item, path);
	return err;
}

// Report progress; nonzero means the user cancelled.
static int notify(struct fm_progress *pr) {
	return pr && pr->update && pr->update(pr);
}

static const struct fm_provider_ops *prov(const char *path) {
	return fm_provider_for_path(path);
}

#define lower fm_lower

// AmigaDOS names are case-insensitive: is path inside (or equal to) dir?
static int path_within(const char *path, const char *dir) {
	int i = 0;
	if (!dir[0])
		return 0;
	while (dir[i]) {
		if (lower(path[i]) != lower(dir[i]))
			return 0;
		i++;
	}
	return path[i] == 0 || path[i] == '/' || dir[i - 1] == ':'
	       || dir[i - 1] == '/'; // "X.zip/": an archive root
}

int fm_path_same(const char *a, const char *b) {
	while (*a && lower(*a) == lower(*b)) {
		a++;
		b++;
	}
	return *a == 0 && *b == 0;
}

const char *fm_err_text(int err) {
	switch (err) {
	case 0:                 return "ok";
	case FM_ERR_NOTFOUND:   return "not found";
	case FM_ERR_EXISTS:     return "already exists";
	case FM_ERR_PROT:       return "protected";
	case FM_ERR_NOMEM:      return "out of memory";
	case FM_ERR_NOTSUP:     return "not supported";
	case FM_ERR_BADARCHIVE: return "damaged archive";
	case FM_ERR_CANCEL:     return "cancelled";
	case FM_ERR_XDEV:       return "other volume";
	case FM_ERR_NOTEMPTY:   return "not empty";
	case FM_ERR_FULL:       return "disk full";
	case FM_ERR_INUSE:      return "in use";
	default:                return "I/O error";
	}
}

void fm_prot_string(ULONG prot, char *out) {
	static const char letters[] = "hsparwed";
	int i;
	for (i = 0; i < 8; i++)
		out[i] = (prot & (1UL << (7 - i))) ? letters[i] : '-';
	out[8] = 0;
}

// ---- copy -----------------------------------------------------------------

// Copy the single file src_buf -> dst_buf. On any failure or cancel the
// partial destination is removed.
static int copy_file(const struct fm_entry *se, struct fm_progress *pr) {
	const struct fm_provider_ops *ps = prov(src_buf), *pd = prov(dst_buf);
	struct fm_entry de;
	struct fm_file *in, *out;
	int err = 0;

	if (pd->stat(dst_buf, &de) == 0)
		return fail_at(dst_buf, FM_ERR_EXISTS);
	if (pr) {
		pr->item = src_buf;
		pr->bytes_done = 0;
		pr->bytes_total = se->size;
	}
	if (notify(pr))
		return fail_at(src_buf, FM_ERR_CANCEL);
	in = ps->open(src_buf, FM_OPEN_READ);
	if (!in)
		return fail_at(src_buf, ps->error());
	out = pd->open(dst_buf, FM_OPEN_WRITE);
	if (!out) {
		err = pd->error();
		ps->close(in);
		return fail_at(dst_buf, err);
	}
	for (;;) {
		LONG n = ps->read(in, copy_buf, FM_OPS_BUFSIZE), w;
		if (n < 0) {
			err = fail_at(src_buf, (int)n);
			break;
		}
		if (n == 0)
			break;
		w = pd->write(out, copy_buf, (ULONG)n);
		if (w < 0) {
			err = fail_at(dst_buf, (int)w);
			break;
		}
		if (pr) {
			pr->bytes_done += (ULONG)n;
			pr->bytes_all += (ULONG)n;
		}
		if (notify(pr)) {
			err = fail_at(src_buf, FM_ERR_CANCEL);
			break;
		}
	}
	ps->close(in);
	pd->close(out);
	if (err) {
		pd->unlink(dst_buf, 1); // partial file cleanup
		if (pr)
			pr->bytes_all -= pr->bytes_done; // it no longer exists
		return err;
	}
	// Preserve every protection bit (lossless, design D4).
	err = pd->set_prot(dst_buf, ~0UL, se->prot, ~se->prot);
	if (err)
		return fail_at(dst_buf, err);
	if (pr) {
		pr->items_done++;
		if (notify(pr))
			return fail_at(src_buf, FM_ERR_CANCEL);
	}
	return 0;
}

// Copy the file or tree at src_buf to dst_buf.
static int copy_tree(struct fm_progress *pr) {
	const struct fm_provider_ops *ps = prov(src_buf), *pd = prov(dst_buf);
	struct fm_entry se, e;
	struct fm_file *d;
	int err;
	LONG r;

	err = ps->stat(src_buf, &se);
	if (err)
		return fail_at(src_buf, err);
	if (!se.is_dir)
		return copy_file(&se, pr);

	err = pd->mkdir(dst_buf);
	if (err)
		return fail_at(dst_buf, err);
	d = ps->opendir(src_buf);
	if (!d)
		return fail_at(src_buf, ps->error());
	while ((r = ps->readdir(d, &e)) > 0) {
		int sl = push(src_buf, (const char *)e.name);
		int dl = push(dst_buf, (const char *)e.name);
		if (sl < 0 || dl < 0) {
			if (sl >= 0)
				pop(src_buf, sl);
			if (dl >= 0)
				pop(dst_buf, dl);
			err = fail_at(src_buf, FM_ERR_NOMEM);
			break;
		}
		err = copy_tree(pr);
		pop(src_buf, sl);
		pop(dst_buf, dl);
		if (err)
			break;
	}
	ps->closedir(d);
	if (!err && r < 0)
		err = fail_at(src_buf, (int)r);
	if (err)
		return err;
	err = pd->set_prot(dst_buf, ~0UL, se.prot, ~se.prot);
	if (err)
		return fail_at(dst_buf, err);
	if (pr)
		pr->items_done++;
	return 0;
}

int fm_op_copy(const char *src, const char *dst, struct fm_progress *pr) {
	failed_item[0] = 0;
	if (!copy_buf)
		return FM_ERR_NOMEM;
	if (set_path(src_buf, src) || set_path(dst_buf, dst))
		return fail_at(src, FM_ERR_NOMEM);
	if (!prov(src_buf) || !prov(dst_buf))
		return fail_at(src, FM_ERR_NOTSUP);
	if (path_within(dst_buf, src_buf)) // copying a directory into itself
		return fail_at(dst, FM_ERR_NOTSUP);
	if (pr && !pr->op)
		pr->op = "Copy";
	return copy_tree(pr);
}

// ---- delete ---------------------------------------------------------------

// Delete the file or tree at src_buf. A directory is emptied by reopening
// it and deleting its first entry until none is left: deleting while an
// ExNext() walk is in progress is not safe on AmigaDOS.
static int delete_tree(int force, struct fm_progress *pr) {
	const struct fm_provider_ops *p = prov(src_buf);
	struct fm_entry e;
	int err;

	err = p->stat(src_buf, &e);
	if (err)
		return fail_at(src_buf, err);
	if (!(e.prot & FM_PROT_DELETE) && !force)
		return fail_at(src_buf, FM_ERR_PROT); // before touching contents
	if (pr) {
		pr->item = src_buf;
		pr->bytes_done = pr->bytes_total = 0;
	}
	if (notify(pr))
		return fail_at(src_buf, FM_ERR_CANCEL);
	if (e.is_dir) {
		for (;;) {
			struct fm_file *d = p->opendir(src_buf);
			struct fm_entry c;
			LONG r;
			int len;

			if (!d)
				return fail_at(src_buf, p->error());
			r = p->readdir(d, &c);
			p->closedir(d);
			if (r < 0)
				return fail_at(src_buf, (int)r);
			if (r == 0)
				break;
			len = push(src_buf, (const char *)c.name);
			if (len < 0)
				return fail_at(src_buf, FM_ERR_NOMEM);
			err = delete_tree(force, pr);
			pop(src_buf, len);
			if (err)
				return err;
		}
	}
	err = p->unlink(src_buf, force);
	if (err)
		return fail_at(src_buf, err);
	if (pr && !pr->no_items)
		pr->items_done++;
	return 0;
}

int fm_op_delete(const char *path, int force, struct fm_progress *pr) {
	failed_item[0] = 0;
	if (set_path(src_buf, path))
		return fail_at(path, FM_ERR_NOMEM);
	if (!prov(src_buf))
		return fail_at(path, FM_ERR_NOTSUP);
	if (pr && !pr->op)
		pr->op = "Delete";
	return delete_tree(force, pr);
}

// ---- tally (Properties) ------------------------------------------------------------

static struct {
	struct fm_file *d;
	const struct fm_provider_ops *p;
	UWORD len; // length of tally_path for this level
} tally_st[FM_TALLY_DEPTH];
static int tally_depth;
static char tally_path[FM_MAX_PATH];

static int tally_push(void) {
	const struct fm_provider_ops *p = prov(tally_path);
	struct fm_file *d = p ? p->opendir(tally_path) : 0;
	if (!d)
		return p ? p->error() : FM_ERR_NOTSUP;
	tally_st[tally_depth].d = d;
	tally_st[tally_depth].p = p;
	tally_st[tally_depth].len = (UWORD)strlen(tally_path);
	tally_depth++;
	return 0;
}

int fm_tally_begin(const char *path) {
	tally_depth = 0;
	if (set_path(tally_path, path))
		return FM_ERR_NOMEM;
	return tally_push();
}

int fm_tally_step(struct fm_tally *t) {
	struct fm_entry e;
	int n;

	for (n = 0; n < 4 && tally_depth > 0; n++) {
		int top = tally_depth - 1;
		LONG r = tally_st[top].p->readdir(tally_st[top].d, &e);
		if (r <= 0) { // this drawer is done (or unreadable from here)
			if (r < 0)
				t->partial = 1;
			tally_st[top].p->closedir(tally_st[top].d);
			tally_depth--;
			if (tally_depth > 0)
				tally_path[tally_st[tally_depth - 1].len] = 0;
			continue;
		}
		t->disk += e.disk_size;
		if (!e.is_dir) {
			t->files++;
			t->bytes += e.size;
			continue;
		}
		t->dirs++;
		if (tally_depth >= FM_TALLY_DEPTH
		    || fm_path_join(tally_path, tally_path, (const char *)e.name)) {
			t->partial = 1;
			continue;
		}
		if (tally_push()) { // cannot open it: count it, skip inside
			t->partial = 1;
			tally_path[tally_st[tally_depth - 1].len] = 0;
		}
	}
	return tally_depth > 0;
}

void fm_tally_end(void) {
	while (tally_depth > 0) {
		tally_depth--;
		tally_st[tally_depth].p->closedir(tally_st[tally_depth].d);
	}
}

// ---- flush / test ---------------------------------------------------------------

int fm_op_flush(const char *dest_dir) {
	const struct fm_provider_ops *p = prov(dest_dir);
	return p && p->flush ? p->flush(dest_dir) : 0;
}

static ULONG test_files;

// Read the file src_buf to its end.
static int test_file(const struct fm_entry *e, struct fm_progress *pr) {
	const struct fm_provider_ops *p = prov(src_buf);
	struct fm_file *f;
	LONG n;
	int err = 0;

	if (pr) {
		pr->item = src_buf;
		pr->bytes_done = 0;
		pr->bytes_total = e->size;
	}
	if (notify(pr))
		return fail_at(src_buf, FM_ERR_CANCEL);
	f = p->open(src_buf, FM_OPEN_READ);
	if (!f)
		return fail_at(src_buf, p->error());
	while ((n = p->read(f, copy_buf, FM_OPS_BUFSIZE)) > 0) {
		if (pr) {
			pr->bytes_done += (ULONG)n;
			pr->bytes_all += (ULONG)n;
		}
		if (notify(pr)) {
			err = fail_at(src_buf, FM_ERR_CANCEL);
			break;
		}
	}
	p->close(f);
	if (!err && n < 0)
		err = fail_at(src_buf, (int)n);
	if (!err) {
		test_files++;
		if (pr)
			pr->items_done++;
	}
	return err;
}

static int test_tree(struct fm_progress *pr) {
	const struct fm_provider_ops *p = prov(src_buf);
	struct fm_entry e;
	struct fm_file *d = p->opendir(src_buf);
	int err = 0;
	LONG r;

	if (!d)
		return fail_at(src_buf, p->error());
	while ((r = p->readdir(d, &e)) > 0) {
		int sl = push(src_buf, (const char *)e.name);
		if (sl < 0) {
			err = fail_at(src_buf, FM_ERR_NOMEM);
			break;
		}
		err = e.is_dir ? test_tree(pr) : test_file(&e, pr);
		pop(src_buf, sl);
		if (err)
			break;
	}
	p->closedir(d);
	if (!err && r < 0)
		err = fail_at(src_buf, (int)r);
	return err;
}

int fm_op_test(const char *path, ULONG *files, struct fm_progress *pr) {
	int err;
	failed_item[0] = 0;
	test_files = 0;
	if (!copy_buf)
		return FM_ERR_NOMEM;
	if (set_path(src_buf, path))
		return fail_at(path, FM_ERR_NOMEM);
	if (!prov(src_buf))
		return fail_at(path, FM_ERR_NOTSUP);
	err = test_tree(pr);
	if (files)
		*files = test_files;
	return err;
}

// ---- move / rename / mkdir --------------------------------------------------

int fm_op_move(const char *src, const char *dst, struct fm_progress *pr) {
	const struct fm_provider_ops *ps = prov(src), *pd = prov(dst);
	struct fm_entry e;
	int err;

	failed_item[0] = 0;
	if (!ps || !pd)
		return fail_at(src, FM_ERR_NOTSUP);
	err = ps->stat(src, &e);
	if (err)
		return fail_at(src, err);
	// The source must be deletable or the move would leave two copies.
	if (!(e.prot & FM_PROT_DELETE))
		return fail_at(src, FM_ERR_PROT);
	if (pr && !pr->op)
		pr->op = "Move";
	if (ps == pd) {
		err = ps->rename(src, dst);
		if (err != FM_ERR_XDEV) {
			if (!err && pr) {
				pr->item = src;
				pr->items_done++;
				notify(pr); // already done: cancel has nothing to undo
			}
			return err ? fail_at(src, err) : 0;
		}
	}
	err = fm_op_copy(src, dst, pr);
	if (err)
		return err;
	// The copy counted every item already: removing the originals is
	// part of the same items, not more of them.
	if (pr)
		pr->no_items = 1;
	err = fm_op_delete(src, 0, pr);
	if (pr)
		pr->no_items = 0;
	return err;
}

int fm_op_rename(const char *oldpath, const char *newpath) {
	const struct fm_provider_ops *p = prov(oldpath);
	int err;

	failed_item[0] = 0;
	if (!p || p != prov(newpath))
		return fail_at(oldpath, FM_ERR_XDEV);
	err = p->rename(oldpath, newpath);
	return err ? fail_at(oldpath, err) : 0;
}

int fm_op_mkdir(const char *path) {
	const struct fm_provider_ops *p = prov(path);
	int err;

	failed_item[0] = 0;
	if (!p)
		return fail_at(path, FM_ERR_NOTSUP);
	err = p->mkdir(path);
	return err ? fail_at(path, err) : 0;
}
