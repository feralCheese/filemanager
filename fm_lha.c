// fm_lha - LHA/LZH archive provider. See fm_lha.h.
//
// Format notes (lhasa lib/lha_file_header.c and ext_header.c are the
// reference; delharc agrees): an archive is a sequence of entries, each a
// header followed by its compressed data, ended by a 0 byte or the end of
// the file. All fields little-endian. Header levels:
//   0/1  byte 0 = size of the base header after its first two bytes, byte 1
//        = byte sum of those bytes. Method 2-6, packed size 7, size 11,
//        MS-DOS date/time 15, attribute 19, level 20, name length 21, name,
//        CRC-16 of the data. Level 1 adds the OS id and a chain of extended
//        headers, whose total length is counted in the packed size.
//   2    16-bit total header size at 0; Unix time at 15; CRC-16 21; OS 23;
//        extended headers from 24.
//   3    as 2 with 32-bit sizes (word size 4 at 0, header size at 24).
// Extended header: [size][type][payload], size covering all three; a zero
// size ends the chain. 0x00 CRC-16 of the whole header, 0x01 file name,
// 0x02 directory (0xFF separators), 0x39 multi-volume, 0x40 MS-DOS
// attributes, 0x50 Unix mode, 0x54 Unix time.
// Amiga LhA (OS 'A', and level 0) keeps the AmigaDOS protection byte in the
// attribute field, r/w/e/d inverted as in a FileInfoBlock, and may append
// a file comment after a NUL in the name.
//
// Every entry carries a CRC-16 of its data: reading checks it (and the
// size) at the end of the entry, so damage is reported, not extracted.
#include "support/gcc8_c_support.h"
#include "fm_str.h"
#include "fm_lha.h"
#include "fm_crc.h"
#include "fm_sys.h"
#include "fm_lz5.h"
#include "fm_lh1.h"
#include "fm_lh2.h"
#include "fm_lzs.h"
#include "fm_lh5w.h"

#include <exec/types.h>

#define LBUF 512  // read window per open archive handle (like fm_zip's ZBUF)
#define LSEEN 64  // directory names remembered per listing (dedupe)
#define HBUF 260  // a level 0/1 base header (at most 2 + 255 bytes)

#define RWED (FM_PROT_READ | FM_PROT_WRITE | FM_PROT_EXECUTE | FM_PROT_DELETE)

// How an entry's data is stored.
enum {
	K_UNSUP, // listed, but cannot be extracted (-pm?-, LHark -lh7-, ...)
	K_DIR,
	K_STORE, // -lh0-, -lz4-
	K_LZ5,   // -lh4- .. -lh7-, -lhx-
	K_LH1,
	K_LH2,   // -lh2-, -lh3- (fm_lh2; larc = 1 for -lh3-)
	K_LZS,   // -lzs-
	K_LARC5, // -lz5-
};

// Where the protection bits come from.
enum { P_AMIGA, P_UNIX, P_DOS };

// An open archive file in its own provider (usually AmigaDOS), shared by
// every listing and entry of that archive: copying a tree out holds one
// listing per level plus the entry being read, and each would otherwise
// cost an AmigaDOS file handle (there are FM_ADOS_MAX_FILES).
struct lfh {
	const struct fm_provider_ops *u;
	struct fm_file *f;
	ULONG size;  // archive file size
	ULONG fpos;  // position of the file
	UWORD refs;
	char arch[FM_MAX_PATH];
};

// Buffered, seekable reader over an archive file (fm_zip's zsrc, with the
// file handle shared): a 512-byte window per listing / entry.
struct lsrc {
	struct lfh *h;
	ULONG size;  // archive file size
	ULONG base;  // buf holds bytes [base, base + len)
	UWORD len;
	UBYTE buf[LBUF];
};

// One header, decoded.
struct lent {
	char name[FM_MAX_PATH]; // full name in the archive ("a/b/c.txt")
	ULONG csize, usize;     // packed and original size
	ULONG data;             // offset of the data
	ULONG next;             // offset of the next header
	UWORD crc;              // CRC-16 of the data
	UWORD year;
	UBYTE month, day, hour, minute;
	UBYTE kind, is_dir, multi;
	UBYTE ringbits, offbits; // K_LZ5
	UBYTE larc;              // K_LZS: 1 = -lz5-
	ULONG prot;
};

struct ldir {
	struct lsrc src;
	ULONG next;      // offset of the next header
	UWORD plen;      // length of prefix
	UWORD nseen;
	UBYTE used, done;
	char prefix[FM_MAX_PATH]; // directory inside the archive, "" or "a/b/"
	ULONG seen[LSEEN];        // hashes of directory names already listed
};

struct lfile {
	struct lsrc src;
	ULONG pos;   // next packed byte in the archive file
	ULONG left;  // packed bytes not yet read
	ULONG out;   // bytes delivered so far
	ULONG usize; // expected size
	void *dec;   // decoder state (fm_mem_alloc), decsize bytes
	ULONG decsize;
	UWORD crc, want_crc;
	UBYTE used, kind;
};

#define LFH_MAX 3 // archives open at once (e.g. one listed, one copied from)

static struct lfh lfhs[LFH_MAX];
static struct ldir ldirs[FM_LHA_MAX_DIRS];
static struct lfile lfiles[FM_LHA_MAX_FILES];
static struct lsrc stat_src; // stat() scans with its own window
static struct lent ltmp;     // scratch entry (stack is small)
static UBYTE hbuf[HBUF];     // header scratch
static char fname[FM_MAX_PATH], pname[FM_MAX_PATH]; // name parts
static int last_err;

// One-entry cache for claims(): is this archive path a file?
static char claim_path[FM_MAX_PATH];
static int claim_ok;

static int fail(int e) {
	last_err = e;
	return e;
}

static int lha_error(void) {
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

// Split "DF0:dir/Games.lha/a/b" at the first component ending in ".lha" or
// ".lzh" that is followed by '/': arch = "DF0:dir/Games.lha", *rel = "a/b".
// Same shape as fm_zip's split(); the two extensions are one format.
static int split(const char *path, char *arch, const char **rel) {
	int i, start = 0;

	for (i = 0; path[i] && i < FM_MAX_PATH; i++) {
		if (path[i] == ':') {
			start = i + 1;
		} else if (path[i] == '/') {
			const char *x = path + i - 4;
			int ext = i - start > 4 && x[0] == '.'
				&& lower(x[1]) == 'l'
				&& ((lower(x[2]) == 'h' && lower(x[3]) == 'a')
				    || (lower(x[2]) == 'z'
					&& lower(x[3]) == 'h'));
			if (ext) {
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

// Length of rel without trailing '/'.
static int rel_len(const char *rel) {
	int n = (int)strlen(rel);
	while (n > 0 && rel[n - 1] == '/')
		n--;
	return n;
}

// ---- archive reader -----------------------------------------------------------

static int same_ci(const char *a, const char *b);

static int src_open(struct lsrc *s, const char *arch) {
	struct fm_entry e;
	struct lfh *h = 0;
	int i, r;

	s->h = 0;
	s->base = 0;
	s->len = 0;
	for (i = 0; i < LFH_MAX; i++)
		if (lfhs[i].refs && same_ci(lfhs[i].arch, arch)) {
			h = &lfhs[i];
			h->refs++;
			s->h = h;
			s->size = h->size;
			return 0;
		}
	for (i = 0; i < LFH_MAX; i++)
		if (!lfhs[i].refs) {
			h = &lfhs[i];
			break;
		}
	if (!h)
		return FM_ERR_NOMEM;
	h->u = fm_provider_for_path(arch);
	if (!h->u || h->u == &fm_lha_ops || !h->u->seek)
		return FM_ERR_NOTSUP; // archives inside archives: not supported
	r = h->u->stat(arch, &e);
	if (r)
		return r;
	if (e.is_dir)
		return FM_ERR_NOTSUP;
	h->f = h->u->open(arch, FM_OPEN_READ);
	if (!h->f)
		return h->u->error ? h->u->error() : FM_ERR_IO;
	memcpy(h->arch, arch, FM_MAX_PATH);
	h->size = s->size = e.size;
	h->fpos = 0;
	h->refs = 1;
	s->h = h;
	return 0;
}

static void src_close(struct lsrc *s) {
	struct lfh *h = s->h;
	if (h && h->refs && !--h->refs)
		h->u->close(h->f);
	s->h = 0;
}

static int src_at(struct lsrc *s, ULONG off) {
	struct lfh *h = s->h;
	if (off != h->fpos) {
		int r = h->u->seek(h->f, off);
		if (r)
			return r;
		h->fpos = off;
	}
	return 0;
}

// Load the window with the bytes from off on.
static int src_fill(struct lsrc *s, ULONG off) {
	ULONG want;
	LONG n;
	int r;

	if (off >= s->size)
		return FM_ERR_BADARCHIVE;
	want = s->size - off;
	if (want > LBUF)
		want = LBUF;
	r = src_at(s, off);
	if (r)
		return r;
	n = s->h->u->read(s->h->f, s->buf, want);
	if (n <= 0)
		return n < 0 ? (int)n : FM_ERR_BADARCHIVE;
	s->h->fpos += (ULONG)n;
	s->base = off;
	s->len = (UWORD)n;
	return 0;
}

// Copy n bytes at off into dst (headers and names).
static int src_get(struct lsrc *s, ULONG off, UBYTE *dst, ULONG n) {
	if (off > s->size || n > s->size - off)
		return FM_ERR_BADARCHIVE;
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
static LONG src_read(struct lsrc *s, ULONG off, UBYTE *dst, ULONG n) {
	ULONG k;
	LONG got;
	int r;

	if (n >= LBUF && !(off >= s->base && off < s->base + s->len)) {
		r = src_at(s, off);
		if (r)
			return r;
		got = s->h->u->read(s->h->f, dst, n);
		if (got > 0)
			s->h->fpos += (ULONG)got;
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

// ---- header parsing ------------------------------------------------------------

// MS-DOS date/time (level 0/1).
static void dos_date(ULONG raw, struct lent *z) {
	if (!raw)
		return;
	z->year = (UWORD)(1980 + ((raw >> 25) & 0x7F));
	z->month = (UBYTE)((raw >> 21) & 15);
	z->day = (UBYTE)((raw >> 16) & 31);
	z->hour = (UBYTE)((raw >> 11) & 31);
	z->minute = (UBYTE)((raw >> 5) & 63);
}

// Unix time (level 2/3, extended header 0x54); shown as UTC.
static void unix_date(ULONG t, struct lent *z) {
	LONG days = (LONG)(t / 86400), doe, yoe, doy, mp, y, era;
	ULONG rem = t % 86400;

	if (!t)
		return;
	z->hour = (UBYTE)(rem / 3600);
	z->minute = (UBYTE)(rem / 60 % 60);
	days += 719468; // civil_from_days (H. Hinnant)
	era = days / 146097;
	doe = days - era * 146097;
	yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	y = yoe + era * 400;
	doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	mp = (5 * doy + 2) / 153;
	z->day = (UBYTE)(doy - (153 * mp + 2) / 5 + 1);
	z->month = (UBYTE)(mp < 10 ? mp + 3 : mp - 9);
	z->year = (UWORD)(y + (z->month <= 2));
}

// Method name -> how to read it.
static void set_method(struct lent *z, const UBYTE *m) {
	z->kind = K_UNSUP;
	if (m[0] != '-' || m[4] != '-')
		return;
	if (m[1] == 'l' && m[2] == 'h') {
		switch (m[3]) {
		case 'd': z->kind = K_DIR; break;
		case '0': z->kind = K_STORE; break;
		case '1': z->kind = K_LH1; break;
		case '2':
		case '3': z->kind = K_LH2; z->larc = m[3] == '3'; break;
		case '4':
		case '5': z->kind = K_LZ5; z->ringbits = 13; z->offbits = 4;
			break;
		case '6': z->kind = K_LZ5; z->ringbits = 15; z->offbits = 5;
			break;
		case '7': z->kind = K_LZ5; z->ringbits = 16; z->offbits = 5;
			break;
		case 'x': z->kind = K_LZ5; z->ringbits = 19; z->offbits = 5;
			break;
		}
	} else if (m[1] == 'l' && m[2] == 'z') {
		if (m[3] == '4')
			z->kind = K_STORE;
		else if (m[3] == 's' || m[3] == '5') {
			z->kind = K_LZS;
			z->larc = m[3] == '5';
		}
	}
}

// Copy a name part, cutting at NUL when the writer may hide a comment
// there, turning separators into '/'.
static void take_name(char *dst, const UBYTE *src, ULONG n, int nulcut,
		      int seps) {
	ULONG i, k = 0;

	for (i = 0; i < n && k < FM_MAX_PATH - 1; i++) {
		UBYTE c = src[i];
		if (c == 0 && nulcut)
			break;
		if (seps && (c == '\\' || c == 0xFF))
			c = '/';
		else if (!seps && c == '/')
			c = '_'; // a file name may not carry a path
		dst[k++] = (char)c;
	}
	dst[k] = 0;
}

// z->name = path + name, cleaned like lhasa does: empty and "." parts
// dropped, ".." removes the part before it but never climbs above the
// archive root (an archive must not reach outside the folder it is
// extracted to), leading '/' ignored, ':' replaced.
static void build_name(struct lent *z) {
	char *out = z->name;
	int n = 0, part;
	const char *s;

	for (part = 0; part < 2; part++) {
		s = part ? fname : pname;
		while (*s) {
			const char *e = s;
			int len;
			while (*e && *e != '/')
				e++;
			len = (int)(e - s);
			if (len == 2 && s[0] == '.' && s[1] == '.') {
				while (n > 0 && out[n - 1] != '/')
					n--; // back to the parent
				if (n > 0)
					n--;
			} else if (!(len == 0 || (len == 1 && s[0] == '.'))) {
				int i;
				if (n && n < FM_MAX_PATH - 1)
					out[n++] = '/';
				for (i = 0; i < len && n < FM_MAX_PATH - 1; i++)
					out[n++] = s[i] == ':' ? '_' : s[i];
			}
			s = *e ? e + 1 : e;
		}
	}
	out[n] = 0;
}

// Walk an extended header chain from the size field at q. limit = end of
// the header (level 2/3) or 0 (level 1: the chain runs into the file).
// *endq = position of the terminating zero size; *total = sum of sizes.
static int walk_ext(struct lsrc *s, ULONG q, ULONG limit, int fsz,
		    struct lent *z, int amiga, ULONG *endq, ULONG *total,
		    ULONG *crcpos, UWORD *unix_mode, UBYTE *dosattr,
		    UBYTE *have) {
	UBYTE b[5];
	int guard = 0, r;

	*total = 0;
	for (;;) {
		ULONG sz, plen, ppos;

		r = src_get(s, q, b, (ULONG)fsz);
		if (r)
			return r;
		sz = fsz == 4 ? rd32(b) : rd16(b);
		if (sz == 0)
			break;
		if (sz < (ULONG)fsz + 1 || ++guard > 256
		    || (limit && q + sz > limit))
			return FM_ERR_BADARCHIVE;
		ppos = q + (ULONG)fsz + 1;
		plen = sz - (ULONG)fsz - 1;
		r = src_get(s, ppos - 1, b, 1); // type
		if (r)
			return r;
		switch (b[0]) {
		case 0x00: // CRC-16 of the whole header
			*crcpos = ppos;
			*have |= 1;
			break;
		case 0x01: // file name
		case 0x02: { // directory, 0xFF separated
			ULONG n = plen;
			if (n > FM_MAX_PATH - 1)
				n = FM_MAX_PATH - 1;
			r = src_get(s, ppos, hbuf, n);
			if (r)
				return r;
			if (b[0] == 1)
				take_name(fname, hbuf, n, amiga, 0);
			else
				take_name(pname, hbuf, n, 0, 1);
			break;
		}
		case 0x39: // multi-volume
			z->multi = 1;
			break;
		case 0x42: // 64-bit sizes: refuse what 32 bits cannot hold
			if (plen >= 16) {
				UBYTE w[16];
				if (!src_get(s, ppos, w, 16)
				    && (rd32(w + 4) || rd32(w + 12)))
					z->multi = 1;
			}
			break;
		case 0x40: // MS-DOS attributes
			if (plen >= 1 && !src_get(s, ppos, b, 1)) {
				*dosattr = b[0];
				*have |= 2;
			}
			break;
		case 0x50: // Unix mode
			if (plen >= 2 && !src_get(s, ppos, b, 2)) {
				*unix_mode = (UWORD)rd16(b);
				*have |= 4;
			}
			break;
		case 0x54: // Unix time
			if (plen >= 4 && !src_get(s, ppos, b, 4))
				unix_date(rd32(b), z);
			break;
		}
		*total += sz;
		q += sz;
	}
	*endq = q;
	return 0;
}

// CRC-16 of [from, to) with the two bytes at crcpos counted as zero.
static int header_crc(struct lsrc *s, ULONG from, ULONG to, ULONG crcpos,
		      UWORD *crc) {
	UWORD c = 0;

	while (from < to) {
		ULONG n = to - from, i;
		int r;
		if (n > 64)
			n = 64;
		r = src_get(s, from, hbuf, n);
		if (r)
			return r;
		for (i = 0; i < n; i++)
			if (from + i == crcpos || from + i == crcpos + 1)
				hbuf[i] = 0;
		c = fm_crc16(c, hbuf, n);
		from += n;
	}
	*crc = c;
	return 0;
}

// Protection bits from what the header carries.
static ULONG prot_of(int kind, UBYTE attr, UWORD mode) {
	ULONG p;

	if (kind == P_AMIGA) // FileInfoBlock byte: r/w/e/d set = denied
		return ((ULONG)attr ^ 0x0F) & FM_PROT_ALL;
	if (kind == P_UNIX) {
		p = 0;
		if (mode & 0400)
			p |= FM_PROT_READ;
		if (mode & 0200)
			p |= FM_PROT_WRITE | FM_PROT_DELETE;
		if (mode & 0100)
			p |= FM_PROT_EXECUTE;
		return p;
	}
	p = RWED; // MS-DOS
	if (attr & 0x01)
		p &= ~(ULONG)(FM_PROT_WRITE | FM_PROT_DELETE);
	if (attr & 0x02)
		p |= FM_PROT_HIDDEN;
	return p;
}

// Decode the header at off. 1 = entry in *z, 2 = an entry to skip (a
// symbolic link, or a name that cleans away), 0 = end of archive, <0 error.
static int read_header(struct lsrc *s, ULONG off, struct lent *z) {
	ULONG hs, endq = 0, total = 0, crcpos = 0, hend;
	UWORD mode = 0, crc;
	UBYTE level, os = 0, attr, dosattr = 0, have = 0, unix_area = 0;
	int r, amiga, pk;

	if (off >= s->size)
		return 0;
	r = src_get(s, off, hbuf, 1);
	if (r)
		return r;
	if (hbuf[0] == 0)
		return 0; // end marker
	if (s->size - off < 22)
		return FM_ERR_BADARCHIVE;
	r = src_get(s, off, hbuf, 22);
	if (r)
		return r;
	if (hbuf[2] != '-' || hbuf[6] != '-')
		return FM_ERR_BADARCHIVE; // not an LHA header
	memset(z, 0, sizeof(*z));
	fname[0] = pname[0] = 0;
	set_method(z, hbuf + 2);
	z->csize = rd32(hbuf + 7);
	z->usize = rd32(hbuf + 11);
	attr = hbuf[19];
	level = hbuf[20];

	if (level <= 1) {
		ULONG nl, sum = 0, i;

		hs = hbuf[0];
		if (hs < (level ? 25UL : 22UL))
			return FM_ERR_BADARCHIVE;
		r = src_get(s, off, hbuf, hs + 2);
		if (r)
			return r;
		for (i = 2; i < hs + 2; i++)
			sum += hbuf[i];
		if ((sum & 0xFF) != hbuf[1])
			return FM_ERR_BADARCHIVE; // header damaged
		dos_date(rd32(hbuf + 15), z);
		nl = hbuf[21];
		if ((level ? 25 : 22) + nl > hs)
			return FM_ERR_BADARCHIVE;
		z->crc = (UWORD)rd16(hbuf + 22 + nl);
		if (level == 1) {
			os = hbuf[24 + nl];
		} else if (hs > 22 + nl && hs - 22 - nl >= 12
			   && hbuf[24 + nl] == 'U' && hbuf[25 + nl] == 0) {
			// Level 0 Unix extended area: OS, 0, time, ..., mode,
			// uid, gid.
			const UBYTE *x = hbuf + 24 + nl;
			ULONG xl = hs - 22 - nl;
			os = 'U';
			unix_area = 1;
			unix_date(rd32(x + 2), z);
			mode = (UWORD)rd16(x + xl - 6);
			have |= 4;
		}
		amiga = os == 'A' || (level == 0 && !unix_area);
		take_name(fname, hbuf + 22, nl, amiga, 1);
		// A level 0/1 name may hold the whole path: split it.
		{
			char *sl = 0, *p;
			for (p = fname; *p; p++)
				if (*p == '/')
					sl = p;
			if (sl) {
				char *d = fname;
				memcpy(pname, fname, (unsigned long)(sl - fname));
				pname[sl - fname] = 0;
				for (p = sl + 1; (*d++ = *p++) != 0;)
					; // overlapping: copy forwards
			}
		}
		if (level == 1) {
			r = walk_ext(s, off + hs, 0, 2, z, amiga, &endq, &total,
				     &crcpos, &mode, &dosattr, &have);
			if (r)
				return r;
			if (total > z->csize)
				return FM_ERR_BADARCHIVE;
			z->csize -= total;
			z->data = endq + 2;
		} else {
			z->data = off + hs + 2;
		}
		hend = z->data;
	} else if (level == 2 || level == 3) {
		ULONG q;
		int fsz = level == 3 ? 4 : 2;

		if (level == 2) {
			hs = rd16(hbuf);
			if (hs < 26)
				return FM_ERR_BADARCHIVE;
			r = src_get(s, off, hbuf, 26);
			q = off + 24;
		} else {
			if (rd16(hbuf) != 4)
				return FM_ERR_BADARCHIVE;
			r = src_get(s, off, hbuf, 32);
			hs = r ? 0 : rd32(hbuf + 24);
			q = off + 28;
			if (!r && hs < 32)
				return FM_ERR_BADARCHIVE;
		}
		if (r)
			return r;
		z->crc = (UWORD)rd16(hbuf + 21);
		os = hbuf[23];
		if (level == 2 && os == 'K')
			hs += 2; // OS-9/68k LHA writes the size 2 short
		unix_date(rd32(hbuf + 15), z);
		amiga = os == 'A';
		if (off + hs > s->size)
			return FM_ERR_BADARCHIVE;
		r = walk_ext(s, q, off + hs, fsz, z, amiga, &endq, &total,
			     &crcpos, &mode, &dosattr, &have);
		if (r)
			return r;
		z->data = hend = off + hs;
	} else {
		return FM_ERR_BADARCHIVE; // unknown header level
	}
	if (z->data > s->size || z->csize > s->size - z->data)
		return FM_ERR_BADARCHIVE; // archive shorter than it says
	z->next = z->data + z->csize;
	if (have & 1) {
		UWORD want;
		UBYTE b[2];
		r = src_get(s, crcpos, b, 2);
		if (!r)
			r = header_crc(s, off, hend, crcpos, &crc);
		if (r)
			return r;
		want = (UWORD)rd16(b);
		if (crc != want)
			return FM_ERR_BADARCHIVE;
	}
	// LHark (DOS) writes its own, incompatible -lh7- with OS byte ' ' in
	// a level 1 header (lhasa calls it -lk7-): not readable here.
	if (level == 1 && os == ' ' && z->kind == K_LZ5 && z->ringbits == 16)
		z->kind = K_UNSUP;
	if (have & 2)
		attr = dosattr;
	pk = amiga ? P_AMIGA : (have & 4) ? P_UNIX : P_DOS;
	z->prot = prot_of(pk, attr, mode);
	// Directories: -lhd-, or (Amiga LhA) -lh0- with no data and no name.
	if (z->kind == K_DIR || (z->kind == K_STORE && z->usize == 0
				 && !fname[0] && pname[0]))
		z->is_dir = 1;
	if (z->kind == K_DIR && (have & 4) && (mode & 0170000) == 0120000)
		return 2; // a Unix symbolic link: not representable here
	if (!z->is_dir && !fname[0]) // a file without a name (lhasa's)
		memcpy(fname, "__unknown", 10);
	build_name(z);
	if (!z->name[0])
		return 2;
	return 1;
}

// ---- entry conversion -------------------------------------------------------------

static void fill(struct fm_entry *e, const struct lent *z, const char *nm,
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
	e->prot = z->is_dir || !dir ? z->prot : RWED;
	e->year = z->year;
	e->month = z->month;
	e->day = z->day;
	e->hour = z->hour;
	e->minute = z->minute;
}

// Scan the archive for rel ("a/b" or "a/b/"). 1 = file (z filled),
// 2 = directory (z filled if it has its own entry), 0 = not there, <0 error.
static int find_entry(struct lsrc *s, const char *rel, struct lent *z) {
	ULONG off = 0;
	int rlen = rel_len(rel), r, implied = 0;

	for (;;) {
		r = read_header(s, off, z);
		if (r <= 0)
			break;
		off = z->next;
		if (r == 2 || !prefix_ci(z->name, rel, rlen))
			continue;
		if (z->name[rlen] == 0)
			return z->is_dir ? 2 : 1;
		if (z->name[rlen] == '/')
			implied = 1; // "a/b/c" implies directory a/b
	}
	if (r < 0)
		return r;
	if (implied) {
		memset(z, 0, sizeof(*z));
		z->is_dir = 1;
		z->prot = RWED;
		return 2;
	}
	return 0;
}

// ---- writing a new archive ---------------------------------------------------------
//
// An archive is created by the first write (open for writing / mkdir) into
// "X.lha/..." while X.lha does not exist yet; existing archives are never
// modified. Entries get level-1 headers, OS 'A', the AmigaDOS protection
// byte in the attribute field (as Amiga LhA writes it) and the directory
// part in an extended header 0x02; files are packed with -lh5- (empty ones
// stored as -lh0-), drawers are -lhd- entries. close() patches sizes and
// CRC into the header (and its checksum); set_prot() patches the
// attribute. flush() writes the end-of-archive byte.

#define LIDX 256          // entries indexed for stat/set_prot/unlink
#define NOPOS 0xFFFFFFFFUL

static struct {
	UBYTE active, writing;
	int failed;           // FM_ERR_* of a write that failed
	char arch[FM_MAX_PATH];
	const struct fm_provider_ops *u;
	struct fm_file *f;
	ULONG fpos;           // position of the archive file handle
	ULONG pos;            // end of the last complete entry
	ULONG high;           // highest byte written so far
	ULONG last, prev;     // header of the last entry (NOPOS: none)
	UWORD count, nidx;
	ULONG dostime;        // MS-DOS date/time for every entry
	UWORD crc;            // the entry being written
	ULONG usize, csize, data;
	ULONG cur_hash;       // its name hash, indexed on close
	ULONG idx_hash[LIDX], idx_off[LIDX];
} ws;

static struct lsrc wsrc; // the archive being written, read back ...
static struct lfh wfh;   // ... through the write handle

static UBYTE whdr[HBUF + 3 + FM_MAX_PATH]; // header scratch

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

// Decode the header at off of the archive being written into *z: the
// reader shares the write handle (its position is handed over and back).
static int ws_entry(ULONG off, struct lent *z) {
	int r;

	wfh.u = ws.u;
	wfh.f = ws.f;
	wfh.fpos = ws.fpos;
	wsrc.h = &wfh;
	wsrc.size = ws.pos;
	wsrc.len = 0;
	r = read_header(&wsrc, off, z);
	ws.fpos = wfh.fpos;
	return r == 1 ? 0 : r < 0 ? r : FM_ERR_BADARCHIVE;
}

// Header offset of rel in the archive being written, or NOPOS.
static ULONG ws_find(const char *rel) {
	int n = rel_len(rel), i;
	ULONG h = name_hash(rel, n), off;

	for (i = 0; i < ws.nidx; i++) {
		if (ws.idx_hash[i] != h)
			continue;
		if (ws_entry(ws.idx_off[i], &ltmp) == 0
		    && (int)strlen(ltmp.name) == n
		    && prefix_ci(ltmp.name, rel, n))
			return ws.idx_off[i];
	}
	if (ws.count <= LIDX)
		return NOPOS;
	// More entries than the index holds: walk the ones past it.
	off = ws.idx_off[LIDX - 1];
	if (ws_entry(off, &ltmp))
		return NOPOS;
	off = ltmp.next;
	for (i = LIDX; i < ws.count; i++) {
		ULONG here = off;
		if (ws_entry(here, &ltmp))
			return NOPOS;
		if ((int)strlen(ltmp.name) == n && prefix_ci(ltmp.name, rel, n))
			return here;
		off = ltmp.next;
	}
	return NOPOS;
}

static void ws_index(ULONG hash, ULONG off) {
	if (ws.nidx < LIDX) {
		ws.idx_hash[ws.nidx] = hash;
		ws.idx_off[ws.nidx++] = off;
	}
}

// Start writing arch, or continue the session already writing it.
static int ws_begin(const char *arch) {
	struct fm_entry e;
	const struct fm_provider_ops *u;
	int r;

	if (ws.active)
		return same_ci(ws.arch, arch) ? 0 : FM_ERR_INUSE;
	u = fm_provider_for_path(arch);
	if (!u || u == &fm_lha_ops || !u->seek)
		return FM_ERR_NOTSUP;
	if (u->stat(arch, &e) == 0)
		return FM_ERR_NOTSUP; // existing archives are not modified
	r = fm_lh5w_init(); // encoder memory, held until flush()
	if (r)
		return r;
	ws.f = u->open(arch, FM_OPEN_WRITE);
	if (!ws.f) {
		fm_lh5w_release();
		return u->error ? u->error() : FM_ERR_IO;
	}
	ws.u = u;
	memcpy(ws.arch, arch, FM_MAX_PATH);
	ws.fpos = ws.pos = ws.high = 0;
	ws.last = ws.prev = NOPOS;
	ws.count = ws.nidx = 0;
	ws.writing = 0;
	ws.failed = 0;
	fm_sys_now(&e);
	ws.dostime = ((ULONG)(e.year - 1980) << 25) | ((ULONG)e.month << 21)
		     | ((ULONG)e.day << 16) | ((ULONG)e.hour << 11)
		     | ((ULONG)e.minute << 5);
	ws.active = 1;
	memcpy(claim_path, arch, FM_MAX_PATH); // it is a file now
	claim_ok = 1;
	return 0;
}

static void header_sum(UBYTE *h) {
	ULONG i, sum = 0;
	for (i = 2; i < (ULONG)h[0] + 2; i++)
		sum += h[i];
	h[1] = (UBYTE)sum;
}

// Write a level-1 header for rel at off; *hlen = its length with the
// extended header. dir: a -lhd- entry.
static int ws_header(ULONG off, const char *rel, int dir, ULONG prot,
		     ULONG *hlen) {
	int n = rel_len(rel), cut = n, nl, dl, i;
	UBYTE *h = whdr;
	ULONG hs;

	if (n == 0)
		return FM_ERR_NOTFOUND;
	if (!dir)
		while (cut > 0 && rel[cut - 1] != '/')
			cut--;
	// cut: start of the file name (dir: n, the whole path is directory)
	nl = n - cut;
	dl = dir ? n : (cut > 0 ? cut - 1 : 0);
	if (nl > 200)
		return FM_ERR_NOMEM;
	hs = 25 + (ULONG)nl;
	h[0] = (UBYTE)hs;
	memcpy(h + 2, dir ? "-lhd-" : "-lh5-", 5);
	wr32(h + 7, dl ? 3 + (ULONG)dl + 1 : 0); // packed size + ext header
	wr32(h + 11, 0);
	wr32(h + 15, ws.dostime);
	h[19] = (UBYTE)((prot ^ 0x0F) & 0xFF); // AmigaDOS: r/w/e/d inverted
	h[20] = 1;
	h[21] = (UBYTE)nl;
	memcpy(h + 22, rel + cut, (unsigned long)nl);
	wr16(h + 22 + nl, 0);   // CRC-16, patched on close
	h[24 + nl] = 'A';       // made on an Amiga
	wr16(h + 25 + nl, dl ? 3 + (ULONG)dl + 1 : 0);
	*hlen = hs + 2;
	if (dl) { // extended header 0x02: the directory, 0xFF separated
		UBYTE *x = h + hs + 2;
		x[0] = 0x02;
		for (i = 0; i < dl; i++)
			x[1 + i] = rel[i] == '/' ? 0xFF : (UBYTE)rel[i];
		x[1 + dl] = 0xFF;
		wr16(x + 2 + dl, 0); // end of the chain
		*hlen += 3 + (ULONG)dl + 1;
	}
	header_sum(h);
	return ws_put(off, h, *hlen);
}

// Packed bytes from fm_lh5w go straight after the header.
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
	ULONG hlen = 0;
	int r = ws_begin(arch);

	if (!r && ws.writing)
		r = FM_ERR_INUSE; // one entry at a time
	if (!r && ws_find(rel) != NOPOS)
		r = FM_ERR_EXISTS;
	if (!r)
		r = fm_lh5w_begin(ws_out, 0);
	if (!r) {
		r = ws_header(ws.pos, rel, 0, RWED, &hlen);
		if (r)
			fm_lh5w_abort();
	}
	if (r) {
		fail(r);
		return 0;
	}
	ws.prev = ws.last;
	ws.last = ws.pos;
	ws.data = ws.pos + hlen;
	ws.crc = 0;
	ws.usize = ws.csize = 0;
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
	ws.crc = fm_crc16(ws.crc, (const UBYTE *)buf, len);
	ws.usize += len;
	r = fm_lh5w_write((const UBYTE *)buf, len);
	if (r) {
		ws.failed = r;
		return fail(r);
	}
	return (LONG)len;
}

// Re-read the base header at off into whdr (hs + 2 bytes).
static int ws_base(ULONG off) {
	int r = ws_get(off, whdr, 1);
	if (!r)
		r = ws_get(off, whdr, (ULONG)whdr[0] + 2);
	return r;
}

static int ws_close(void) {
	int r, nl;

	if (!ws.writing)
		return 0;
	ws.writing = 0;
	if (ws.failed) {
		fm_lh5w_abort();
		r = ws.failed;
	} else {
		r = fm_lh5w_end();
	}
	if (!r)
		r = ws_base(ws.last);
	if (!r) {
		ULONG ext = rd32(whdr + 7); // the extended header bytes
		nl = whdr[21];
		if (ws.usize == 0)
			memcpy(whdr + 2, "-lh0-", 5); // nothing to pack
		wr32(whdr + 7, ext + ws.csize);
		wr32(whdr + 11, ws.usize);
		wr16(whdr + 22 + nl, ws.crc);
		header_sum(whdr);
		r = ws_put(ws.last, whdr, (ULONG)whdr[0] + 2);
	}
	if (r) { // drop the entry: the next one overwrites it
		ws.last = ws.prev;
		return fail(r);
	}
	ws_index(ws.cur_hash, ws.last);
	ws.pos = ws.data + ws.csize;
	ws.count++;
	return 0;
}

// ---- provider operations --------------------------------------------------------

// "X.lha/..." and "X.lzh/..." are ours when X.lha/X.lzh is a file (a drawer
// named like an archive stays a drawer) or does not exist yet (copying
// into it creates the archive). Mirrors zip_claims.
static int lha_claims(const char *path) {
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
	u = fm_provider_for_path(arch);
	if (!u || u == &fm_lha_ops)
		return 0; // archives inside archives: not supported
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

static struct fm_file *lha_opendir(const char *path) {
	static char arch[FM_MAX_PATH];
	const char *rel;
	struct ldir *d = 0;
	int i, r, n;

	if (!split(path, arch, &rel)) {
		fail(FM_ERR_NOTFOUND);
		return 0;
	}
	if (ws.active && same_ci(ws.arch, arch)) {
		fail(FM_ERR_INUSE); // being written: listable after flush()
		return 0;
	}
	for (i = 0; i < FM_LHA_MAX_DIRS; i++)
		if (!ldirs[i].used) {
			d = &ldirs[i];
			break;
		}
	if (!d) {
		fail(FM_ERR_NOMEM);
		return 0;
	}
	r = src_open(&d->src, arch);
	if (!r && d->src.size == 0)
		r = FM_ERR_BADARCHIVE; // an empty file is no archive
	if (!r) { // the first header must parse: otherwise not an LHA file
		r = read_header(&d->src, 0, &ltmp);
		if (r == 0)
			r = FM_ERR_BADARCHIVE;
		else if (r > 0)
			r = 0;
	}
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
	d->next = 0;
	d->done = 0;
	d->used = 1;
	return (struct fm_file *)d;
}

static LONG lha_readdir(struct fm_file *f, struct fm_entry *e) {
	struct ldir *d = (struct ldir *)f;
	struct lent *z = &ltmp;

	while (!d->done) {
		const char *rest, *slash;
		int r, nlen, dir, i;
		ULONG h;

		r = read_header(&d->src, d->next, z);
		if (r < 0)
			return fail(r);
		if (r == 0) {
			d->done = 1;
			break;
		}
		d->next = z->next;
		if (r == 2 || !prefix_ci(z->name, d->prefix, d->plen))
			continue;
		rest = z->name + d->plen;
		if (!*rest)
			continue; // the directory's own entry
		for (slash = rest; *slash && *slash != '/'; slash++)
			;
		nlen = (int)(slash - rest);
		dir = *slash == '/' || z->is_dir;
		if (nlen == 0)
			continue;
		if (dir) {
			// "a" and "a/x", "a/y" all name directory a: list it once.
			h = name_hash(rest, nlen);
			for (i = 0; i < d->nseen; i++)
				if (d->seen[i] == h)
					break;
			if (i < d->nseen)
				continue;
			if (d->nseen < LSEEN)
				d->seen[d->nseen++] = h;
		}
		fill(e, z, rest, nlen, dir);
		return 1;
	}
	return 0;
}

static int lha_closedir(struct fm_file *f) {
	struct ldir *d = (struct ldir *)f;
	src_close(&d->src);
	d->used = 0;
	return 0;
}

static int lha_stat(const char *path, struct fm_entry *e) {
	static char arch[FM_MAX_PATH];
	const char *rel, *nm;
	int r, n;

	if (!split(path, arch, &rel))
		return fail(FM_ERR_NOTFOUND);
	if (!*rel) { // the archive root: a directory named like the file
		struct lent none;
		memset(&none, 0, sizeof(none));
		none.prot = RWED;
		for (nm = arch + strlen(arch); nm > arch && nm[-1] != '/'
		     && nm[-1] != ':'; nm--)
			;
		fill(e, &none, nm, (int)strlen(nm), 1);
		e->prot = RWED;
		return 0;
	}
	if (ws.active && same_ci(ws.arch, arch)) { // being written
		ULONG off = ws_find(rel);
		r = off == NOPOS ? 0 : ws_entry(off, &ltmp);
		if (!r && off != NOPOS)
			r = ltmp.is_dir ? 2 : 1;
	} else {
		r = src_open(&stat_src, arch);
		if (!r)
			r = find_entry(&stat_src, rel, &ltmp);
		src_close(&stat_src);
	}
	if (r < 0)
		return fail(r);
	if (r == 0)
		return fail(FM_ERR_NOTFOUND);
	n = rel_len(rel);
	for (nm = rel + n; nm > rel && nm[-1] != '/'; nm--)
		;
	fill(e, &ltmp, nm, (int)(rel + n - nm), r == 2);
	return 0;
}

// Packed bytes for the decoders, up to the entry's packed size.
static int lha_in(void *ctx, UBYTE *buf, ULONG max) {
	struct lfile *lf = (struct lfile *)ctx;
	LONG got;

	if (!lf->left)
		return 0;
	if (max > lf->left)
		max = lf->left;
	got = src_read(&lf->src, lf->pos, buf, max);
	if (got == 0)
		return FM_ERR_BADARCHIVE; // archive shorter than it says
	if (got > 0) {
		lf->pos += (ULONG)got;
		lf->left -= (ULONG)got;
	}
	return (int)got;
}

static struct fm_file *lha_open(const char *path, ULONG mode) {
	static char arch[FM_MAX_PATH];
	const char *rel;
	struct lfile *lf = 0;
	struct lent *z = &ltmp;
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
	for (i = 0; i < FM_LHA_MAX_FILES; i++)
		if (!lfiles[i].used) {
			lf = &lfiles[i];
			break;
		}
	if (!lf) {
		fail(FM_ERR_NOMEM);
		return 0;
	}
	lf->dec = 0;
	r = src_open(&lf->src, arch);
	if (!r) {
		r = find_entry(&lf->src, rel, z);
		if (r == 0)
			r = FM_ERR_NOTFOUND;
		else if (r == 2)
			r = FM_ERR_NOTSUP; // a directory
		else if (r == 1)
			r = (z->kind == K_UNSUP || z->multi) ? FM_ERR_NOTSUP
			    : (z->kind == K_STORE && z->csize != z->usize)
				? FM_ERR_BADARCHIVE
			    : 0;
	}
	if (!r) {
		lf->pos = z->data;
		lf->left = z->csize;
		lf->out = 0;
		lf->usize = z->usize;
		lf->crc = 0;
		lf->want_crc = z->crc;
		lf->kind = z->kind;
		switch (z->kind) {
		case K_LZ5:
			lf->decsize = sizeof(struct fm_lz5) + (1UL << z->ringbits);
			break;
		case K_LH1:
			lf->decsize = sizeof(struct fm_lh1);
			break;
		case K_LH2:
			lf->decsize = sizeof(struct fm_lh2);
			break;
		case K_LZS:
			lf->decsize = sizeof(struct fm_lzs);
			break;
		default:
			lf->decsize = 0;
		}
		if (lf->decsize && z->usize) {
			lf->dec = fm_mem_alloc(lf->decsize);
			if (!lf->dec)
				r = FM_ERR_NOMEM;
		}
	}
	if (!r && lf->dec) {
		if (z->kind == K_LZ5) {
			struct fm_lz5 *s = (struct fm_lz5 *)lf->dec;
			fm_lz5_begin(s, lha_in, lf, (UBYTE *)(s + 1),
				     z->ringbits, z->offbits);
		} else if (z->kind == K_LH1) {
			fm_lh1_begin((struct fm_lh1 *)lf->dec, lha_in, lf);
		} else if (z->kind == K_LH2) {
			fm_lh2_begin((struct fm_lh2 *)lf->dec, lha_in, lf,
				     z->larc);
		} else {
			fm_lzs_begin((struct fm_lzs *)lf->dec, lha_in, lf,
				     z->larc);
		}
	}
	if (r) {
		if (lf->dec)
			fm_mem_free(lf->dec, lf->decsize);
		lf->dec = 0;
		src_close(&lf->src);
		fail(r);
		return 0;
	}
	lf->used = 1;
	return (struct fm_file *)lf;
}

static LONG lha_read(struct fm_file *f, void *buf, ULONG len) {
	struct lfile *lf = (struct lfile *)f;
	LONG got;

	if (f == (struct fm_file *)&ws)
		return fail(FM_ERR_IO); // write handle
	if (len > lf->usize - lf->out)
		len = lf->usize - lf->out; // never decode past the entry
	if (!len) {
		got = 0;
	} else if (!lf->dec) { // stored
		got = src_read(&lf->src, lf->pos, (UBYTE *)buf,
			       len > lf->left ? lf->left : len);
		if (got == 0)
			got = FM_ERR_BADARCHIVE; // archive shorter than it says
		if (got > 0) {
			lf->pos += (ULONG)got;
			lf->left -= (ULONG)got;
		}
	} else if (lf->kind == K_LZ5) {
		got = fm_lz5_run((struct fm_lz5 *)lf->dec, (UBYTE *)buf, len);
	} else if (lf->kind == K_LH1) {
		got = fm_lh1_run((struct fm_lh1 *)lf->dec, (UBYTE *)buf, len);
	} else if (lf->kind == K_LH2) {
		got = fm_lh2_run((struct fm_lh2 *)lf->dec, (UBYTE *)buf, len);
	} else {
		got = fm_lzs_run((struct fm_lzs *)lf->dec, (UBYTE *)buf, len);
	}
	if (got < 0)
		return fail((int)got);
	if (got == 0) {
		// End of the entry: it must be complete and intact, or the
		// copy fails and fm_ops removes the partial file.
		if (lf->out != lf->usize || lf->crc != lf->want_crc)
			return fail(FM_ERR_BADARCHIVE);
		return 0;
	}
	lf->out += (ULONG)got;
	lf->crc = fm_crc16(lf->crc, (const UBYTE *)buf, (ULONG)got);
	return got;
}

static int lha_close(struct fm_file *f) {
	struct lfile *lf = (struct lfile *)f;
	if (f == (struct fm_file *)&ws)
		return ws_close();
	if (lf->dec)
		fm_mem_free(lf->dec, lf->decsize);
	lf->dec = 0;
	src_close(&lf->src);
	lf->used = 0;
	return 0;
}

static LONG lha_write(struct fm_file *f, const void *buf, ULONG len) {
	if (f != (struct fm_file *)&ws)
		return fail(FM_ERR_NOTSUP);
	return ws_write(buf, len);
}

// The archive being written, if path is inside it (rel = the part after).
static int in_session(const char *path, const char **rel) {
	static char arch[FM_MAX_PATH];
	return split(path, arch, rel) && ws.active && same_ci(ws.arch, arch);
}

static int lha_unlink(const char *path, int force) {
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
	// end marker, is written over it.
	ws.pos = off;
	ws.last = ws.prev;
	ws.prev = NOPOS;
	ws.count--;
	if (ws.nidx > 0 && ws.idx_off[ws.nidx - 1] == off)
		ws.nidx--;
	return 0;
}

static int lha_rename(const char *oldpath, const char *newpath) {
	(void)oldpath;
	(void)newpath;
	return fail(FM_ERR_NOTSUP);
}

static int lha_mkdir(const char *path) {
	static char arch[FM_MAX_PATH];
	const char *rel;
	ULONG hlen;
	int r;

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
	r = ws_header(ws.pos, rel, 1, RWED, &hlen);
	if (r)
		return fail(r);
	ws.prev = ws.last;
	ws.last = ws.pos;
	ws_index(name_hash(rel, rel_len(rel)), ws.pos);
	ws.pos += hlen;
	ws.count++;
	return 0;
}

static int lha_set_prot(const char *path, ULONG mask, ULONG setbits,
			ULONG clearbits) {
	const char *rel;
	ULONG off, old;
	int r;

	if (!in_session(path, &rel))
		return fail(FM_ERR_NOTSUP);
	if (!*rel)
		return 0;
	off = ws_find(rel);
	if (off == NOPOS)
		return fail(FM_ERR_NOTFOUND);
	r = ws_base(off);
	if (r)
		return fail(r);
	old = ((ULONG)whdr[19] ^ 0x0F) & FM_PROT_ALL;
	old = ((old & ~(clearbits & mask)) | (setbits & mask)) & FM_PROT_ALL;
	whdr[19] = (UBYTE)((old ^ 0x0F) & 0xFF);
	header_sum(whdr);
	r = ws_put(off, whdr, (ULONG)whdr[0] + 2);
	return r ? fail(r) : 0;
}

// Finish the archive being written: the end-of-archive byte, close.
static int lha_flush(const char *path) {
	const char *rel;
	UBYTE end = 0;
	int r;

	if (!in_session(path, &rel))
		return 0;
	if (ws.writing) { // an entry left open: drop it
		fm_lh5w_abort();
		ws.writing = 0;
		ws.last = ws.prev;
	}
	// Bytes after it (an entry cut off by a cancel was longer than what
	// replaced it; KS1.3 cannot shorten a file) are ignored by readers.
	r = ws_put(ws.pos, &end, 1);
	ws.u->close(ws.f);
	ws.active = 0;
	fm_lh5w_release();
	return r ? fail(r) : 0;
}

const struct fm_provider_ops fm_lha_ops = {
	.name = "lha",
	// Shown, not editable: protection bits come from the archive's Amiga
	// metadata; nothing in an archive can be changed in place.
	.attributes = FM_ATTR_SIZE | FM_ATTR_DATE | FM_ATTR_PROT,
	.prot_bits = 0,
	.archive_ext = ".lha", // .lzh is read too: create proposes .lha only
	.claims = lha_claims,
	.error = lha_error,
	.opendir = lha_opendir,
	.readdir = lha_readdir,
	.closedir = lha_closedir,
	.stat = lha_stat,
	.open = lha_open,
	.read = lha_read,
	.write = lha_write,
	.close = lha_close,
	.seek = 0,
	.unlink = lha_unlink,
	.rename = lha_rename,
	.mkdir = lha_mkdir,
	.set_prot = lha_set_prot,
	.volinfo = 0,
	.flush = lha_flush,
};
