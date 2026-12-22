// fm_zip - ZIP archive provider (tasks 6.x). See fm_zip.h.
//
// Format notes (PKWARE APPNOTE): the End Of Central Directory record (EOCD,
// "PK\5\6", 22 bytes + comment) sits at the end of the file and points to
// the central directory: one "PK\1\2" record per entry (46 bytes + name +
// extra + comment) with sizes, DOS date/time, host system and external
// attributes. Entry data follows a "PK\3\4" local header (30 bytes + name
// + extra) at the offset the central record gives. All fields little-endian.
// ZIP64, multi-disk and encrypted archives are refused (FM_ERR_NOTSUP).
// Reading: listing, stat, open/read below; writing new archives: the
// "writing a new archive" section.
#include "support/gcc8_c_support.h"
#include "fm_str.h"
#include "fm_zip.h"
#include "fm_inflate.h"
#include "fm_crc.h"
#include "fm_deflate.h"
#include "fm_sys.h"

#include <exec/types.h>

#define ZBUF 512   // read window per open archive handle
#define ZSEEN 64   // directory names remembered per listing (dedupe)

#define SIG_EOCD    0x06054b50UL
#define SIG_CENTRAL 0x02014b50UL
#define SIG_LOCAL   0x04034b50UL

#define RWED (FM_PROT_READ | FM_PROT_WRITE | FM_PROT_EXECUTE | FM_PROT_DELETE)

// Buffered, seekable reader over the archive file, which lives in another
// provider (usually AmigaDOS).
struct zsrc {
	const struct fm_provider_ops *u;
	struct fm_file *f;
	ULONG size;  // archive file size
	ULONG base;  // buf holds bytes [base, base + len)
	ULONG fpos;  // position of the underlying file
	UWORD len;
	UBYTE buf[ZBUF];
};

// One central directory record, decoded.
struct zent {
	char  name[FM_MAX_PATH]; // full name in the archive ("a/b/c.txt")
	UWORD flags, method, time, date;
	UBYTE host;              // "version made by" high byte: 0 DOS, 1 Amiga, 3 Unix
	ULONG crc, csize, usize, ext, lho;
};

struct zdir {
	struct zsrc src;
	ULONG next;      // offset of the next central record
	UWORD left;      // central records not yet read
	UWORD plen;      // length of prefix
	UWORD nseen;
	UBYTE used;
	char  prefix[FM_MAX_PATH]; // directory inside the archive, "" or "a/b/"
	ULONG seen[ZSEEN];         // hashes of directory names already listed
};

struct zfile {
	struct zsrc src;
	ULONG pos;   // next compressed byte in the archive file
	ULONG left;  // compressed bytes not yet read
	ULONG out;   // bytes delivered so far
	ULONG usize; // expected uncompressed size
	ULONG crc, want_crc;
	UBYTE used, inflating;
};

static struct zdir zdirs[FM_ZIP_MAX_DIRS];
static struct zfile zfiles[FM_ZIP_MAX_FILES];
static struct zsrc stat_src;  // stat() scans with its own window
static struct zent ztmp;      // scratch record (stack is only ~4K)
static int last_err;

// One-entry cache for claims(): is this archive path a file?
static char claim_path[FM_MAX_PATH];
static int claim_ok;

static int fail(int e) {
	last_err = e;
	return e;
}

static int zip_error(void) {
	return last_err;
}

static ULONG rd16(const UBYTE *p) {
	return (ULONG)p[0] | ((ULONG)p[1] << 8);
}

static ULONG rd32(const UBYTE *p) {
	return rd16(p) | (rd16(p + 2) << 16);
}

#define lower fm_lower

// ---- paths ------------------------------------------------------------------

// Split "DF0:dir/Games.zip/a/b" at the first component ending in ".zip"
// that is followed by '/': arch = "DF0:dir/Games.zip", *rel = "a/b".
static int split(const char *path, char *arch, const char **rel) {
	int i, start = 0;

	for (i = 0; path[i] && i < FM_MAX_PATH; i++) {
		if (path[i] == ':') {
			start = i + 1;
		} else if (path[i] == '/') {
			const char *x = path + i - 4;
			if (i - start > 4 && x[0] == '.' && lower(x[1]) == 'z'
			    && lower(x[2]) == 'i' && lower(x[3]) == 'p') {
				memcpy(arch, path, (unsigned long)i);
				arch[i] = 0;
				*rel = path + i + 1;
				return 1;
			}
			start = i + 1;
		}
	}
	return 0;
}

static int same_ci(const char *a, const char *b) {
	while (*a && lower(*a) == lower(*b)) {
		a++;
		b++;
	}
	return *a == 0 && *b == 0;
}

static int prefix_ci(const char *s, const char *p, int n) {
	int i;
	for (i = 0; i < n; i++)
		if (lower(s[i]) != lower(p[i]))
			return 0;
	return 1;
}

static ULONG name_hash(const char *s, int n) {
	ULONG h = 2166136261UL; // FNV-1a, case-insensitive
	int i;
	for (i = 0; i < n; i++)
		h = (h ^ (ULONG)lower((UBYTE)s[i])) * 16777619UL;
	return h;
}

// ---- archive reader -------------------------------------------------------------

static int src_open(struct zsrc *s, const char *arch) {
	struct fm_entry e;
	int r;

	s->f = 0;
	s->u = fm_provider_for_path(arch);
	if (!s->u || s->u == &fm_zip_ops || !s->u->seek)
		return FM_ERR_NOTSUP; // archives inside archives: not supported
	r = s->u->stat(arch, &e);
	if (r)
		return r;
	if (e.is_dir)
		return FM_ERR_NOTSUP;
	s->f = s->u->open(arch, FM_OPEN_READ);
	if (!s->f)
		return s->u->error ? s->u->error() : FM_ERR_IO;
	s->size = e.size;
	s->base = s->fpos = 0;
	s->len = 0;
	return 0;
}

static void src_close(struct zsrc *s) {
	if (s->f)
		s->u->close(s->f);
	s->f = 0;
}

static int src_at(struct zsrc *s, ULONG off) {
	if (off != s->fpos) {
		int r = s->u->seek(s->f, off);
		if (r)
			return r;
		s->fpos = off;
	}
	return 0;
}

// Load the window with the bytes from off on.
static int src_fill(struct zsrc *s, ULONG off) {
	ULONG want;
	LONG n;
	int r;

	if (off >= s->size)
		return FM_ERR_BADARCHIVE;
	want = s->size - off;
	if (want > ZBUF)
		want = ZBUF;
	r = src_at(s, off);
	if (r)
		return r;
	n = s->u->read(s->f, s->buf, want);
	if (n <= 0)
		return n < 0 ? (int)n : FM_ERR_BADARCHIVE;
	s->fpos += (ULONG)n;
	s->base = off;
	s->len = (UWORD)n;
	return 0;
}

// Copy n bytes at off into dst (n small: headers and names).
static int src_get(struct zsrc *s, ULONG off, UBYTE *dst, ULONG n) {
	while (n) {
		ULONG k;
		if (off < s->base || off >= s->base + s->len) {
			int r = src_fill(s, off);
			if (r)
				return r;
		}
		k = s->base + s->len - off;
		if (k > n)
			k = n;
		memcpy(dst, s->buf + (off - s->base), k);
		dst += k;
		off += k;
		n -= k;
	}
	return 0;
}

// Read up to n data bytes at off; big reads bypass the window.
static LONG src_read(struct zsrc *s, ULONG off, UBYTE *dst, ULONG n) {
	ULONG k;
	LONG got;
	int r;

	if (n >= ZBUF && !(off >= s->base && off < s->base + s->len)) {
		r = src_at(s, off);
		if (r)
			return r;
		got = s->u->read(s->f, dst, n);
		if (got > 0)
			s->fpos += (ULONG)got;
		return got;
	}
	if (off < s->base || off >= s->base + s->len) {
		r = src_fill(s, off);
		if (r)
			return r;
	}
	k = s->base + s->len - off;
	if (k > n)
		k = n;
	memcpy(dst, s->buf + (off - s->base), k);
	return (LONG)k;
}

// Find the EOCD record, scanning back from the end (the comment after it
// may be up to 65535 bytes). Gives the central directory offset and the
// number of records.
static int find_eocd(struct zsrc *s, ULONG *cd_off, UWORD *count) {
	ULONG lowest, start, end = s->size;
	UBYTE h[22];
	int r, i;

	if (s->size < 22)
		return FM_ERR_BADARCHIVE;
	lowest = s->size > 65535UL + 22 ? s->size - (65535UL + 22) : 0;
	for (;;) {
		start = end - lowest > ZBUF ? end - ZBUF : lowest;
		r = src_fill(s, start);
		if (r)
			return r;
		for (i = (int)(end - start) - 4; i >= 0; i--) {
			const UBYTE *p = s->buf + i;
			ULONG pos = start + (ULONG)i, cd, cdsize, n;
			if (p[0] != 'P' || p[1] != 'K' || p[2] != 5 || p[3] != 6
			    || pos + 22 > s->size)
				continue;
			r = src_get(s, pos, h, 22);
			if (r)
				return r;
			if (pos + 22 + rd16(h + 20) > s->size) { // not it
				r = src_fill(s, start);
				if (r)
					return r;
				continue;
			}
			if (rd16(h + 4) || rd16(h + 6))
				return FM_ERR_NOTSUP; // multi-disk
			n = rd16(h + 10);
			cdsize = rd32(h + 12);
			cd = rd32(h + 16);
			if (n == 0xFFFF || cd == 0xFFFFFFFFUL)
				return FM_ERR_NOTSUP; // ZIP64
			if (cd > pos || cdsize > pos - cd)
				return FM_ERR_BADARCHIVE;
			*cd_off = cd;
			*count = (UWORD)n;
			return 0;
		}
		if (start == lowest)
			return FM_ERR_BADARCHIVE; // no EOCD: not a ZIP file
		end = start + 3; // overlap: a signature may straddle windows
	}
}

// Decode the central record at *off and advance *off past it.
static int read_central(struct zsrc *s, ULONG *off, struct zent *z) {
	UBYTE h[46];
	ULONG nl, xl, cl, n, i, skip = 0;
	int r = src_get(s, *off, h, 46);

	if (r)
		return r;
	if (rd32(h) != SIG_CENTRAL)
		return FM_ERR_BADARCHIVE;
	z->host = h[5];
	z->flags = (UWORD)rd16(h + 8);
	z->method = (UWORD)rd16(h + 10);
	z->time = (UWORD)rd16(h + 12);
	z->date = (UWORD)rd16(h + 14);
	z->crc = rd32(h + 16);
	z->csize = rd32(h + 20);
	z->usize = rd32(h + 24);
	nl = rd16(h + 28);
	xl = rd16(h + 30);
	cl = rd16(h + 32);
	z->ext = rd32(h + 38);
	z->lho = rd32(h + 42);
	n = nl < FM_MAX_PATH - 1 ? nl : FM_MAX_PATH - 1;
	r = src_get(s, *off + 46, (UBYTE *)z->name, n);
	if (r)
		return r;
	z->name[n] = 0;
	for (i = 0; i < n; i++)
		if (z->name[i] == '\\')
			z->name[i] = '/'; // some old DOS zippers
	while (z->name[skip] == '/')
		skip++; // absolute names: treat as relative
	for (i = 0; skip && i + skip <= n; i++)
		z->name[i] = z->name[i + skip]; // overlapping: copy forwards
	*off += 46 + nl + xl + cl;
	return 0;
}

// ---- entry conversion -------------------------------------------------------------

// Protection bits from the host system's external attributes.
static ULONG prot_of(const struct zent *z) {
	ULONG hi = z->ext >> 16, p;

	switch (z->host) {
	case 1: // Amiga (Info-ZIP): the protection word, r/w/e/d as "allowed"
		return hi & FM_PROT_ALL;
	case 3:  // Unix
	case 19: // OS X: owner permission bits of st_mode
		if (!hi)
			break;
		p = 0;
		if (hi & 0400)
			p |= FM_PROT_READ;
		if (hi & 0200)
			p |= FM_PROT_WRITE | FM_PROT_DELETE;
		if (hi & 0100)
			p |= FM_PROT_EXECUTE;
		return p;
	}
	p = RWED; // MS-DOS attributes in the low byte
	if (z->ext & 0x01)
		p &= ~(ULONG)(FM_PROT_WRITE | FM_PROT_DELETE); // read-only
	if (z->ext & 0x02)
		p |= FM_PROT_HIDDEN;
	return p;
}

static int attr_dir(const struct zent *z) {
	if (z->host == 3 || z->host == 19)
		return ((z->ext >> 16) & 0170000UL) == 0040000UL;
	return z->host == 0 && (z->ext & 0x10);
}

static void fill(struct fm_entry *e, const struct zent *z, const char *nm,
		 int nlen, int dir) {
	int i;

	memset(e, 0, sizeof(*e));
	if (nlen > FM_MAX_NAME - 1)
		nlen = FM_MAX_NAME - 1;
	for (i = 0; i < nlen; i++)
		e->name[i] = (UBYTE)nm[i];
	e->is_dir = (UBYTE)dir;
	e->type = dir ? FM_TYPE_DIR : FM_TYPE_FILE;
	e->size = dir ? 0 : z->usize;
	e->disk_size = dir ? 0 : z->csize; // packed size inside the archive
	e->prot = prot_of(z);
	if (z->date) { // DOS date/time: years since 1980, 2-second steps
		e->year = (UWORD)(1980 + (z->date >> 9));
		e->month = (UBYTE)((z->date >> 5) & 15);
		e->day = (UBYTE)(z->date & 31);
		e->hour = (UBYTE)(z->time >> 11);
		e->minute = (UBYTE)((z->time >> 5) & 63);
	}
}

// Scan the whole central directory of s for rel ("a/b" or "a/b/").
// Returns 1 = file (z filled), 2 = directory, 0 = not there, <0 = error.
static int find_entry(struct zsrc *s, const char *rel, struct zent *z) {
	ULONG off;
	UWORD left;
	int rlen = (int)strlen(rel), r;

	while (rlen > 0 && rel[rlen - 1] == '/')
		rlen--;
	r = find_eocd(s, &off, &left);
	if (r)
		return r;
	while (left--) {
		r = read_central(s, &off, z);
		if (r)
			return r;
		if (!prefix_ci(z->name, rel, rlen))
			continue;
		if (z->name[rlen] == 0)
			return attr_dir(z) ? 2 : 1;
		if (z->name[rlen] == '/')
			return 2; // explicit "a/b/" or implied by "a/b/c"
	}
	return 0;
}

// ---- writing a new archive (6.3) ------------------------------------------------
//
// An archive is created by the first write (open for writing / mkdir) into
// "X.zip/..." while X.zip does not exist yet; existing archives are never
// modified. Each entry is written as a local header with placeholder sizes,
// then its data (deflated, or nothing for a directory); close() patches the
// header. Protection bits travel in a private local extra field ("FM", the
// Amiga protection word, positive logic) so set_prot() after the copy can
// change them. flush() walks the local headers once and appends the central
// directory (host Amiga, protection in the high word of the external
// attributes - Info-ZIP's convention, read back by prot_of()) and the EOCD.
// One archive is written at a time; its own listing waits for flush().

#define ZIDX 256          // entries indexed for stat/set_prot/unlink
#define NOPOS 0xFFFFFFFFUL
#define EXTRA_FM 0x4D46   // "FM" little-endian
#define LOCAL_EXTRA 8     // ID, size, protection

static struct {
	UBYTE active, writing;
	int failed;           // FM_ERR_* of a write that failed
	char arch[FM_MAX_PATH];
	const struct fm_provider_ops *u;
	struct fm_file *f;
	ULONG fpos;           // position of the archive file handle
	ULONG pos;            // end of the last complete entry
	ULONG high;           // highest byte written so far
	ULONG last, prev;     // local header of the last entry (NOPOS: none)
	UWORD count, nidx;
	UWORD time, date;     // DOS date/time for every entry
	ULONG crc, usize, csize, data; // the entry being written
	ULONG cur_hash;                // its name hash, indexed on close
	ULONG idx_hash[ZIDX], idx_off[ZIDX];
} ws;

static UBYTE whdr[46 + FM_MAX_PATH + LOCAL_EXTRA]; // header scratch

static void wr16(UBYTE *p, ULONG v) {
	p[0] = (UBYTE)v;
	p[1] = (UBYTE)(v >> 8);
}

static void wr32(UBYTE *p, ULONG v) {
	wr16(p, v);
	wr16(p + 2, v >> 16);
}

static int ws_seek(ULONG off) {
	if (off != ws.fpos) {
		int r = ws.u->seek(ws.f, off);
		if (r)
			return r;
		ws.fpos = off;
	}
	return 0;
}

static int ws_put(ULONG off, const UBYTE *buf, ULONG n) {
	LONG w;
	int r = ws_seek(off);
	if (r)
		return r;
	w = ws.u->write(ws.f, buf, n);
	if (w < 0)
		return (int)w;
	ws.fpos += n;
	if (ws.fpos > ws.high)
		ws.high = ws.fpos;
	return 0;
}

static int ws_get(ULONG off, UBYTE *buf, ULONG n) {
	LONG got;
	int r = ws_seek(off);
	if (r)
		return r;
	got = ws.u->read(ws.f, buf, n);
	if (got < 0)
		return (int)got;
	ws.fpos += (ULONG)got;
	return got == (LONG)n ? 0 : FM_ERR_BADARCHIVE;
}

// Length of rel without trailing '/'.
static int rel_len(const char *rel) {
	int n = (int)strlen(rel);
	while (n > 0 && rel[n - 1] == '/')
		n--;
	return n;
}

// Read the local header at off into *z (host Amiga, protection from our
// extra field) and give the offset of the next one.
static int ws_entry(ULONG off, struct zent *z, ULONG *next) {
	ULONG nl, xl, n;
	int r = ws_get(off, whdr, 30);

	if (r)
		return r;
	if (rd32(whdr) != SIG_LOCAL)
		return FM_ERR_BADARCHIVE;
	z->method = (UWORD)rd16(whdr + 8);
	z->time = (UWORD)rd16(whdr + 10);
	z->date = (UWORD)rd16(whdr + 12);
	z->crc = rd32(whdr + 14);
	z->csize = rd32(whdr + 18);
	z->usize = rd32(whdr + 22);
	nl = rd16(whdr + 26);
	xl = rd16(whdr + 28);
	z->flags = 0;
	z->lho = off;
	z->host = 1;
	z->ext = (ULONG)RWED << 16;
	n = nl < FM_MAX_PATH - 1 ? nl : FM_MAX_PATH - 1;
	r = ws_get(off + 30, (UBYTE *)z->name, n);
	if (r)
		return r;
	z->name[n] = 0;
	if (xl >= LOCAL_EXTRA) {
		r = ws_get(off + 30 + nl, whdr, LOCAL_EXTRA);
		if (r)
			return r;
		if (rd16(whdr) == EXTRA_FM)
			z->ext = rd32(whdr + 4) << 16;
	}
	*next = off + 30 + nl + xl + z->csize;
	return 0;
}

// Local header offset of rel in the archive being written, or NOPOS.
static ULONG ws_find(const char *rel) {
	int n = rel_len(rel), i;
	ULONG h = name_hash(rel, n), off, next;

	for (i = 0; i < ws.nidx; i++) {
		if (ws.idx_hash[i] != h)
			continue;
		if (ws_entry(ws.idx_off[i], &ztmp, &next) == 0
		    && rel_len(ztmp.name) == n && prefix_ci(ztmp.name, rel, n))
			return ws.idx_off[i];
	}
	if (ws.count <= ZIDX)
		return NOPOS;
	// More entries than the index holds: walk the ones past it.
	off = ws.idx_off[ZIDX - 1];
	if (ws_entry(off, &ztmp, &off))
		return NOPOS;
	for (i = ZIDX; i < ws.count; i++) {
		ULONG here = off;
		if (ws_entry(here, &ztmp, &off))
			return NOPOS;
		if (rel_len(ztmp.name) == n && prefix_ci(ztmp.name, rel, n))
			return here;
	}
	return NOPOS;
}

// Start writing arch, or continue the session already writing it.
static int ws_begin(const char *arch) {
	struct fm_entry e;
	const struct fm_provider_ops *u;

	if (ws.active)
		return same_ci(ws.arch, arch) ? 0 : FM_ERR_INUSE;
	u = fm_provider_for_path(arch);
	if (!u || u == &fm_zip_ops || !u->seek)
		return FM_ERR_NOTSUP;
	if (u->stat(arch, &e) == 0)
		return FM_ERR_NOTSUP; // existing archives are not modified
	ws.f = u->open(arch, FM_OPEN_WRITE);
	if (!ws.f)
		return u->error ? u->error() : FM_ERR_IO;
	ws.u = u;
	memcpy(ws.arch, arch, FM_MAX_PATH);
	ws.fpos = ws.pos = ws.high = 0;
	ws.last = ws.prev = NOPOS;
	ws.count = ws.nidx = 0;
	ws.writing = 0;
	ws.failed = 0;
	fm_sys_now(&e);
	ws.date = (UWORD)(((e.year - 1980) << 9) | (e.month << 5) | e.day);
	ws.time = (UWORD)((e.hour << 11) | (e.minute << 5));
	ws.active = 1;
	memcpy(claim_path, arch, FM_MAX_PATH); // it is a file now
	claim_ok = 1;
	return 0;
}

// Write a local header for name (nlen bytes) at off.
static int ws_local(ULONG off, const char *name, int nlen, UWORD method,
		    ULONG crc, ULONG csize, ULONG usize, ULONG prot) {
	wr32(whdr, SIG_LOCAL);
	wr16(whdr + 4, 20);     // version needed: deflate
	wr16(whdr + 6, 0);      // flags
	wr16(whdr + 8, method);
	wr16(whdr + 10, ws.time);
	wr16(whdr + 12, ws.date);
	wr32(whdr + 14, crc);
	wr32(whdr + 18, csize);
	wr32(whdr + 22, usize);
	wr16(whdr + 26, (ULONG)nlen);
	wr16(whdr + 28, LOCAL_EXTRA);
	memcpy(whdr + 30, name, (unsigned long)nlen);
	wr16(whdr + 30 + nlen, EXTRA_FM);
	wr16(whdr + 32 + nlen, 4);
	wr32(whdr + 34 + nlen, prot & FM_PROT_ALL);
	return ws_put(off, whdr, 30 + (ULONG)nlen + LOCAL_EXTRA);
}

static void ws_index(const char *rel, ULONG off) {
	if (ws.nidx < ZIDX) {
		ws.idx_hash[ws.nidx] = name_hash(rel, rel_len(rel));
		ws.idx_off[ws.nidx++] = off;
	}
}

// Name in the archive: rel without trailing '/', plus '/' for a directory.
static int ws_name(const char *rel, int dir, char *out) {
	int n = rel_len(rel);
	if (n == 0 || n + dir >= FM_MAX_PATH)
		return FM_ERR_NOMEM;
	memcpy(out, rel, (unsigned long)n);
	if (dir)
		out[n++] = '/';
	out[n] = 0;
	return n;
}

// Compressed bytes from fm_deflate go straight after the local header.
static LONG ws_out(void *ctx, const UBYTE *buf, ULONG n) {
	int r;
	(void)ctx;
	r = ws_put(ws.data + ws.csize, buf, n);
	if (r)
		return r;
	ws.csize += n;
	return (LONG)n;
}

static struct fm_file *ws_open(const char *arch, const char *rel) {
	static char name[FM_MAX_PATH];
	int n, r = ws_begin(arch);

	if (!r && ws.writing)
		r = FM_ERR_INUSE; // one entry at a time
	if (!r && ws_find(rel) != NOPOS)
		r = FM_ERR_EXISTS;
	if (!r) {
		n = ws_name(rel, 0, name);
		r = n < 0 ? n : 0;
	}
	if (!r)
		r = fm_deflate_begin(ws_out, 0);
	if (!r) {
		r = ws_local(ws.pos, name, n, 8, 0, 0, 0, RWED);
		if (r)
			fm_deflate_abort();
	}
	if (r) {
		fail(r);
		return 0;
	}
	ws.prev = ws.last;
	ws.last = ws.pos;
	ws.data = ws.pos + 30 + (ULONG)n + LOCAL_EXTRA;
	ws.crc = ws.usize = ws.csize = 0;
	ws.cur_hash = name_hash(rel, rel_len(rel));
	ws.failed = 0;
	ws.writing = 1;
	return (struct fm_file *)&ws;
}

static LONG ws_write(const void *buf, ULONG len) {
	int r;
	if (!ws.writing)
		return fail(FM_ERR_IO);
	if (ws.failed)
		return fail(ws.failed);
	ws.crc = fm_crc32(ws.crc, (const UBYTE *)buf, len);
	ws.usize += len;
	r = fm_deflate_write((const UBYTE *)buf, len);
	if (r) {
		ws.failed = r;
		return fail(r);
	}
	return (LONG)len;
}

static int ws_close(void) {
	UBYTE b[12];
	int r;

	if (!ws.writing)
		return 0;
	ws.writing = 0;
	if (ws.failed) {
		fm_deflate_abort();
		r = ws.failed;
	} else {
		r = fm_deflate_end();
	}
	if (!r) {
		wr32(b, ws.crc);
		wr32(b + 4, ws.csize);
		wr32(b + 8, ws.usize);
		r = ws_put(ws.last + 14, b, 12);
	}
	if (r) { // drop the entry: the next one overwrites it
		ws.last = ws.prev;
		return fail(r);
	}
	if (ws.nidx < ZIDX) {
		ws.idx_hash[ws.nidx] = ws.cur_hash;
		ws.idx_off[ws.nidx++] = ws.last;
	}
	ws.pos = ws.data + ws.csize;
	ws.count++;
	return 0;
}

// ---- provider operations --------------------------------------------------------

static int zip_claims(const char *path) {
	static char arch[FM_MAX_PATH];
	const char *rel;
	const struct fm_provider_ops *u;
	struct fm_entry e;
	int ok, r;

	if (!split(path, arch, &rel))
		return 0;
	// The archive being written: its file is open for writing, so its
	// own provider calls it "in use" - but it is ours until flush().
	if (ws.active && same_ci(ws.arch, arch))
		return 10;
	if (claim_path[0] && same_ci(claim_path, arch))
		return claim_ok ? 10 : 0;
	// "X.zip/..." is ours if X.zip is a file (a drawer named like an
	// archive stays a drawer) or does not exist yet (writing into it
	// creates the archive). Only answers about existing things are cached.
	u = fm_provider_for_path(arch);
	if (!u || u == &fm_zip_ops)
		return 0;
	r = u->stat(arch, &e);
	if (r == FM_ERR_NOTFOUND)
		return 10;
	if (r)
		return 0;
	ok = !e.is_dir;
	memcpy(claim_path, arch, FM_MAX_PATH);
	claim_ok = ok;
	return ok ? 10 : 0;
}

static struct fm_file *zip_opendir(const char *path) {
	static char arch[FM_MAX_PATH];
	const char *rel;
	struct zdir *d = 0;
	int i, r, n;

	if (!split(path, arch, &rel)) {
		fail(FM_ERR_NOTFOUND);
		return 0;
	}
	if (ws.active && same_ci(ws.arch, arch)) {
		fail(FM_ERR_INUSE); // being written: listable after flush()
		return 0;
	}
	for (i = 0; i < FM_ZIP_MAX_DIRS; i++)
		if (!zdirs[i].used) {
			d = &zdirs[i];
			break;
		}
	if (!d) {
		fail(FM_ERR_NOMEM);
		return 0;
	}
	r = src_open(&d->src, arch);
	if (!r)
		r = find_eocd(&d->src, &d->next, &d->left);
	if (r) {
		src_close(&d->src);
		fail(r);
		return 0;
	}
	for (n = 0; rel[n] && n < FM_MAX_PATH - 2; n++)
		d->prefix[n] = rel[n];
	if (n > 0 && d->prefix[n - 1] != '/')
		d->prefix[n++] = '/';
	d->prefix[n] = 0;
	d->plen = (UWORD)n;
	d->nseen = 0;
	d->used = 1;
	return (struct fm_file *)d;
}

static LONG zip_readdir(struct fm_file *f, struct fm_entry *e) {
	struct zdir *d = (struct zdir *)f;
	struct zent *z = &ztmp;

	while (d->left) {
		const char *rest, *slash;
		int r, nlen, dir, i;
		ULONG h;

		d->left--;
		r = read_central(&d->src, &d->next, z);
		if (r)
			return fail(r);
		if (!prefix_ci(z->name, d->prefix, d->plen))
			continue;
		rest = z->name + d->plen;
		if (!*rest)
			continue; // the directory's own record
		for (slash = rest; *slash && *slash != '/'; slash++)
			;
		nlen = (int)(slash - rest);
		dir = *slash == '/' || attr_dir(z);
		if (nlen == 0)
			continue;
		if (dir) {
			// "a/" and "a/x", "a/y" all name directory a: list it once.
			h = name_hash(rest, nlen);
			for (i = 0; i < d->nseen; i++)
				if (d->seen[i] == h)
					break;
			if (i < d->nseen)
				continue;
			if (d->nseen < ZSEEN)
				d->seen[d->nseen++] = h;
		}
		fill(e, z, rest, nlen, dir);
		return 1;
	}
	return 0;
}

static int zip_closedir(struct fm_file *f) {
	struct zdir *d = (struct zdir *)f;
	src_close(&d->src);
	d->used = 0;
	return 0;
}

static int zip_stat(const char *path, struct fm_entry *e) {
	static char arch[FM_MAX_PATH];
	const char *rel, *nm;
	int r, n;

	if (!split(path, arch, &rel))
		return fail(FM_ERR_NOTFOUND);
	if (!*rel) { // the archive root: a directory named like the file
		struct zent none;
		memset(&none, 0, sizeof(none));
		for (nm = arch + strlen(arch); nm > arch && nm[-1] != '/'
		     && nm[-1] != ':'; nm--)
			;
		fill(e, &none, nm, (int)strlen(nm), 1);
		e->prot = RWED;
		return 0;
	}
	if (ws.active && same_ci(ws.arch, arch)) { // being written
		ULONG off = ws_find(rel), next;
		r = off == NOPOS ? 0 : ws_entry(off, &ztmp, &next);
		if (!r && off != NOPOS)
			r = ztmp.name[0] && ztmp.name[strlen(ztmp.name) - 1] == '/'
			    ? 2 : 1;
	} else {
		r = src_open(&stat_src, arch);
		if (!r)
			r = find_entry(&stat_src, rel, &ztmp);
		src_close(&stat_src);
	}
	if (r < 0)
		return fail(r);
	if (r == 0)
		return fail(FM_ERR_NOTFOUND);
	n = (int)strlen(rel);
	while (n > 0 && rel[n - 1] == '/')
		n--;
	for (nm = rel + n; nm > rel && nm[-1] != '/'; nm--)
		;
	fill(e, &ztmp, nm, (int)(rel + n - nm), r == 2);
	return 0;
}

static LONG zip_inflate_in(void *ctx, UBYTE *buf, ULONG max);

static struct fm_file *zip_open(const char *path, ULONG mode) {
	static char arch[FM_MAX_PATH];
	const char *rel;
	struct zfile *zf = 0;
	struct zent *z = &ztmp;
	UBYTE h[30];
	int i, r;

	if (!split(path, arch, &rel) || !*rel) {
		fail(FM_ERR_NOTSUP);
		return 0;
	}
	if (mode != FM_OPEN_READ)
		return ws_open(arch, rel); // new archives only
	if (ws.active && same_ci(ws.arch, arch)) {
		fail(FM_ERR_INUSE);
		return 0;
	}
	for (i = 0; i < FM_ZIP_MAX_FILES; i++)
		if (!zfiles[i].used) {
			zf = &zfiles[i];
			break;
		}
	if (!zf) {
		fail(FM_ERR_NOMEM);
		return 0;
	}
	r = src_open(&zf->src, arch);
	if (!r) {
		r = find_entry(&zf->src, rel, z);
		if (r == 0)
			r = FM_ERR_NOTFOUND;
		else if (r == 2)
			r = FM_ERR_NOTSUP; // a directory
		else if (r == 1)
			r = (z->flags & 1) ? FM_ERR_NOTSUP // encrypted
			    : (z->method != 0 && z->method != 8) ? FM_ERR_NOTSUP
			    : (z->method == 0 && z->csize != z->usize)
				? FM_ERR_BADARCHIVE
			    : 0;
	}
	if (!r)
		r = src_get(&zf->src, z->lho, h, 30);
	if (!r && rd32(h) != SIG_LOCAL)
		r = FM_ERR_BADARCHIVE;
	if (!r) {
		zf->pos = z->lho + 30 + rd16(h + 26) + rd16(h + 28);
		zf->left = z->csize;
		zf->out = 0;
		zf->usize = z->usize;
		zf->crc = 0;
		zf->want_crc = z->crc;
		zf->inflating = z->method == 8;
		if (zf->pos > zf->src.size || zf->left > zf->src.size - zf->pos)
			r = FM_ERR_BADARCHIVE;
	}
	if (!r && zf->inflating)
		r = fm_inflate_begin(zip_inflate_in, zf); // one stream at a time
	if (r) {
		src_close(&zf->src);
		fail(r);
		return 0;
	}
	zf->used = 1;
	return (struct fm_file *)zf;
}

// Compressed bytes for the inflater, up to the entry's compressed size.
static LONG zip_inflate_in(void *ctx, UBYTE *buf, ULONG max) {
	struct zfile *zf = (struct zfile *)ctx;
	LONG got;

	if (!zf->left)
		return 0;
	if (max > zf->left)
		max = zf->left;
	got = src_read(&zf->src, zf->pos, buf, max);
	if (got == 0)
		return FM_ERR_BADARCHIVE; // archive shorter than it says
	if (got > 0) {
		zf->pos += (ULONG)got;
		zf->left -= (ULONG)got;
	}
	return got;
}

static LONG zip_read(struct fm_file *f, void *buf, ULONG len) {
	struct zfile *zf = (struct zfile *)f;
	LONG got;

	if (f == (struct fm_file *)&ws)
		return fail(FM_ERR_IO); // write handle

	if (zf->inflating) {
		got = fm_inflate_read((UBYTE *)buf, len);
	} else if (!zf->left) {
		got = 0;
	} else {
		if (len > zf->left)
			len = zf->left;
		got = src_read(&zf->src, zf->pos, (UBYTE *)buf, len);
		if (got == 0)
			got = FM_ERR_BADARCHIVE; // archive shorter than it says
		if (got > 0) {
			zf->pos += (ULONG)got;
			zf->left -= (ULONG)got;
		}
	}
	if (got < 0)
		return fail((int)got);
	zf->out += (ULONG)got;
	if (zf->out > zf->usize)
		return fail(FM_ERR_BADARCHIVE); // more data than recorded
	if (got == 0) {
		// End of the entry: it must be complete and intact, or the
		// copy fails and fm_ops removes the partial file.
		if (zf->out != zf->usize || zf->crc != zf->want_crc)
			return fail(FM_ERR_BADARCHIVE);
		return 0;
	}
	zf->crc = fm_crc32(zf->crc, (const UBYTE *)buf, (ULONG)got);
	return got;
}

static int zip_close(struct fm_file *f) {
	struct zfile *zf = (struct zfile *)f;
	if (f == (struct fm_file *)&ws)
		return ws_close();
	if (zf->inflating)
		fm_inflate_end();
	zf->inflating = 0;
	src_close(&zf->src);
	zf->used = 0;
	return 0;
}

static LONG zip_write(struct fm_file *f, const void *buf, ULONG len) {
	if (f != (struct fm_file *)&ws)
		return fail(FM_ERR_NOTSUP);
	return ws_write(buf, len);
}

// The archive being written, if path is inside it (rel = the part after).
static int in_session(const char *path, const char **rel) {
	static char arch[FM_MAX_PATH];
	return split(path, arch, rel) && ws.active && same_ci(ws.arch, arch);
}

static int zip_unlink(const char *path, int force) {
	const char *rel;
	ULONG off;

	(void)force;
	if (!in_session(path, &rel) || !*rel)
		return fail(FM_ERR_NOTSUP); // archives are not modified in place
	off = ws_find(rel);
	if (off == NOPOS)
		return fail(FM_ERR_NOTFOUND);
	if (off != ws.last || ws.writing)
		return fail(FM_ERR_NOTSUP); // only the entry just written
	// Cut it off (a cancelled or failed copy): the next entry, or the
	// central directory, is written over it.
	ws.pos = off;
	ws.last = ws.prev;
	ws.prev = NOPOS;
	ws.count--;
	if (ws.nidx > 0 && ws.idx_off[ws.nidx - 1] == off)
		ws.nidx--;
	return 0;
}

static int zip_rename(const char *oldpath, const char *newpath) {
	(void)oldpath;
	(void)newpath;
	return fail(FM_ERR_NOTSUP);
}

static int zip_mkdir(const char *path) {
	static char arch[FM_MAX_PATH], name[FM_MAX_PATH];
	const char *rel;
	int n, r;

	if (!split(path, arch, &rel))
		return fail(FM_ERR_NOTSUP);
	r = ws_begin(arch);
	if (r)
		return fail(r);
	if (!*rel)
		return 0; // the archive itself: created
	if (ws.writing)
		return fail(FM_ERR_INUSE);
	if (ws_find(rel) != NOPOS)
		return fail(FM_ERR_EXISTS);
	n = ws_name(rel, 1, name);
	if (n < 0)
		return fail(n);
	r = ws_local(ws.pos, name, n, 0, 0, 0, 0, RWED);
	if (r)
		return fail(r);
	ws.prev = ws.last;
	ws.last = ws.pos;
	ws_index(rel, ws.pos);
	ws.pos += 30 + (ULONG)n + LOCAL_EXTRA;
	ws.count++;
	return 0;
}

static int zip_set_prot(const char *path, ULONG mask, ULONG setbits,
			ULONG clearbits) {
	const char *rel;
	ULONG off, nl, old;
	int r;

	if (!in_session(path, &rel))
		return fail(FM_ERR_NOTSUP);
	if (!*rel)
		return 0;
	off = ws_find(rel);
	if (off == NOPOS)
		return fail(FM_ERR_NOTFOUND);
	r = ws_get(off, whdr, 30);
	if (r)
		return fail(r);
	nl = rd16(whdr + 26);
	if (rd16(whdr + 28) < LOCAL_EXTRA)
		return fail(FM_ERR_NOTSUP);
	r = ws_get(off + 30 + nl, whdr, LOCAL_EXTRA);
	if (r)
		return fail(r);
	if (rd16(whdr) != EXTRA_FM)
		return fail(FM_ERR_NOTSUP);
	old = rd32(whdr + 4);
	wr32(whdr, ((old & ~(clearbits & mask)) | (setbits & mask))
		   & FM_PROT_ALL);
	r = ws_put(off + 30 + nl + 4, whdr, 4);
	return r ? fail(r) : 0;
}

// Finish the archive being written: central directory + EOCD, close.
static int zip_flush(const char *path) {
	const char *rel;
	ULONG off = 0, out, next, nl, ext, comment;
	UWORD i;
	int r = 0;

	if (!in_session(path, &rel))
		return 0;
	if (ws.writing) { // an entry left open: drop it
		fm_deflate_abort();
		ws.writing = 0;
		ws.last = ws.prev;
	}
	out = ws.pos;
	for (i = 0; i < ws.count && !r; i++) {
		r = ws_entry(off, &ztmp, &next);
		if (r)
			break;
		nl = strlen(ztmp.name);
		ext = ztmp.ext;
		if (nl && ztmp.name[nl - 1] == '/')
			ext |= 0x10; // MS-DOS directory bit, for other tools
		wr32(whdr, SIG_CENTRAL);
		whdr[4] = 20;           // made by: spec 2.0 ...
		whdr[5] = 1;            // ... on an Amiga
		wr16(whdr + 6, 20);
		wr16(whdr + 8, 0);
		wr16(whdr + 10, ztmp.method);
		wr16(whdr + 12, ztmp.time);
		wr16(whdr + 14, ztmp.date);
		wr32(whdr + 16, ztmp.crc);
		wr32(whdr + 20, ztmp.csize);
		wr32(whdr + 24, ztmp.usize);
		wr16(whdr + 28, nl);
		wr16(whdr + 30, 0);     // extra
		wr16(whdr + 32, 0);     // comment
		wr16(whdr + 34, 0);     // disk
		wr16(whdr + 36, 0);     // internal attributes
		wr32(whdr + 38, ext);
		wr32(whdr + 42, off);
		memcpy(whdr + 46, ztmp.name, nl);
		r = ws_put(out, whdr, 46 + nl);
		out += 46 + nl;
		off = next;
	}
	if (!r) {
		// Bytes after the EOCD (an entry cut off by a cancel was longer
		// than what replaced it) become the archive comment.
		comment = ws.high > out + 22 ? ws.high - (out + 22) : 0;
		if (comment > 65535)
			comment = 0;
		wr32(whdr, SIG_EOCD);
		wr16(whdr + 4, 0);
		wr16(whdr + 6, 0);
		wr16(whdr + 8, ws.count);
		wr16(whdr + 10, ws.count);
		wr32(whdr + 12, out - ws.pos);
		wr32(whdr + 16, ws.pos);
		wr16(whdr + 20, comment);
		r = ws_put(out, whdr, 22);
	}
	ws.u->close(ws.f);
	ws.active = 0;
	return r ? fail(r) : 0;
}

const struct fm_provider_ops fm_zip_ops = {
	.name = "zip",
	// Shown, not editable: protection bits come from the archive's host
	// attributes; nothing in an archive can be changed in place.
	.attributes = FM_ATTR_SIZE | FM_ATTR_DATE | FM_ATTR_PROT,
	.prot_bits = 0,
	.archive_ext = ".zip", // copying into "<name>.zip/" creates one
	.claims = zip_claims,
	.error = zip_error,
	.opendir = zip_opendir,
	.readdir = zip_readdir,
	.closedir = zip_closedir,
	.stat = zip_stat,
	.open = zip_open,
	.read = zip_read,
	.write = zip_write,
	.close = zip_close,
	.seek = 0,
	.unlink = zip_unlink,
	.rename = zip_rename,
	.mkdir = zip_mkdir,
	.set_prot = zip_set_prot,
	.volinfo = 0,
	.flush = zip_flush,
};
