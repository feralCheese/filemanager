// fm_inflate - streaming DEFLATE decoder. See fm_inflate.h.
//
// The decoder follows zlib's puff.c (Mark Adler's reference inflater):
// canonical Huffman codes stored as count-per-length + sorted symbols,
// decoded a bit at a time. puff needs the whole output in memory; this
// version keeps a 32K circular window instead and is a resumable state
// machine, so fm_inflate_read() can stop after any byte: a pending match
// copy, a stored block's remaining length and the current block's tables
// all survive between calls.
#include "support/gcc8_c_support.h"
#include "fm_inflate.h"
#include "fm_provider.h"
#include "fm_sys.h"

#define WSIZE 32768UL
#define WMASK (WSIZE - 1)
#define IBUF 512
#define MAXBITS 15

enum { M_HEADER, M_STORED, M_HUFF, M_DONE };

struct huff {
	short *count;  // codes per length, [0..MAXBITS]
	short *symbol; // symbols ordered by code
};

static short lencnt[MAXBITS + 1], lensym[288];
static short distcnt[MAXBITS + 1], distsym[30];
static struct huff lencode = { lencnt, lensym };
static struct huff distcode = { distcnt, distsym };
static short lengths[320]; // code lengths while building tables

const UWORD fm_dfl_lbase[29] = { // match length for symbols 257..285
	3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
	35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
const UBYTE fm_dfl_lext[29] = {
	0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
	3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
const UWORD fm_dfl_dbase[30] = { // match distance for symbols 0..29
	1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
	257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
	8193, 12289, 16385, 24577 };
const UBYTE fm_dfl_dext[30] = {
	0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
	7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static UBYTE *win, *ibuf;      // from FM_POOL_ARCHIVE
static fm_inflate_input in_fn;
static void *in_ctx;
static UWORD ipos, ilen;       // input buffer state
static ULONG bitbuf;           // bits not yet used, LSB first
static int bitcnt;
static int err, busy, mode, last;
static UWORD wpos;             // next window position
static ULONG total;            // bytes produced (distance check)
static ULONG stored_left;      // bytes left in a stored block
static UWORD copy_len, copy_dist; // match copy in progress

int fm_inflate_init(void) {
	if (!win) {
		win = fm_pool_alloc(FM_POOL_ARCHIVE, WSIZE);
		ibuf = fm_pool_alloc(FM_POOL_ARCHIVE, IBUF);
		if (!win || !ibuf)
			win = ibuf = 0;
	}
	return win != 0;
}

// ---- input --------------------------------------------------------------------

static int nextbyte(void) {
	if (ipos == ilen) {
		LONG n;
		if (err)
			return -1;
		n = in_fn(in_ctx, ibuf, IBUF);
		if (n <= 0) { // compressed data ended before the stream did
			err = n < 0 ? (int)n : FM_ERR_BADARCHIVE;
			return -1;
		}
		ilen = (UWORD)n;
		ipos = 0;
	}
	return ibuf[ipos++];
}

static int bits(int need) {
	ULONG val = bitbuf;
	while (bitcnt < need) {
		int c = nextbyte();
		if (c < 0)
			return 0;
		val |= (ULONG)c << bitcnt;
		bitcnt += 8;
	}
	bitbuf = val >> need;
	bitcnt -= need;
	return (int)(val & ((1UL << need) - 1));
}

// ---- Huffman codes ----------------------------------------------------------------

// Next symbol of code h; -1 on bad data or input end (err set).
static int decode(const struct huff *h) {
	int code = 0, first = 0, index = 0, len, count;
	ULONG b = bitbuf;
	int left = bitcnt;
	const short *next = h->count + 1;

	for (len = 1; len <= MAXBITS; len++) {
		if (left == 0) {
			int c = nextbyte();
			if (c < 0)
				return -1;
			b = (ULONG)c;
			left = 8;
		}
		code |= (int)(b & 1);
		b >>= 1;
		left--;
		count = *next++;
		if (code - count < first) { // the code is this long
			bitbuf = b;
			bitcnt = left;
			return h->symbol[index + (code - first)];
		}
		index += count;
		first += count;
		first <<= 1;
		code <<= 1;
	}
	err = FM_ERR_BADARCHIVE; // no such code
	return -1;
}

// Build h from n code lengths. 0 = complete code, >0 = incomplete,
// <0 = over-subscribed (invalid).
static int construct(struct huff *h, const short *length, int n) {
	short offs[MAXBITS + 1];
	int symbol, len, left;

	for (len = 0; len <= MAXBITS; len++)
		h->count[len] = 0;
	for (symbol = 0; symbol < n; symbol++)
		h->count[length[symbol]]++;
	if (h->count[0] == n)
		return 0; // no codes: complete, but decode() will fail
	left = 1;
	for (len = 1; len <= MAXBITS; len++) {
		left <<= 1;
		left -= h->count[len];
		if (left < 0)
			return left;
	}
	offs[1] = 0;
	for (len = 1; len < MAXBITS; len++)
		offs[len + 1] = (short)(offs[len] + h->count[len]);
	for (symbol = 0; symbol < n; symbol++)
		if (length[symbol] != 0)
			h->symbol[offs[length[symbol]]++] = (short)symbol;
	return left;
}

// ---- block headers ----------------------------------------------------------------

static void stored(void) {
	int a, b, c, d;
	ULONG len;

	bitbuf = 0; // stored data starts at a byte boundary
	bitcnt = 0;
	a = nextbyte();
	b = nextbyte();
	c = nextbyte();
	d = nextbyte();
	if (err)
		return;
	len = (ULONG)(a | (b << 8));
	if (((ULONG)(c | (d << 8)) ^ 0xFFFFUL) != len) {
		err = FM_ERR_BADARCHIVE;
		return;
	}
	stored_left = len;
	mode = M_STORED;
}

static void fixed(void) {
	int s;
	for (s = 0; s < 144; s++)
		lengths[s] = 8;
	for (; s < 256; s++)
		lengths[s] = 9;
	for (; s < 280; s++)
		lengths[s] = 7;
	for (; s < 288; s++)
		lengths[s] = 8;
	construct(&lencode, lengths, 288);
	for (s = 0; s < 30; s++)
		lengths[s] = 5;
	construct(&distcode, lengths, 30);
	mode = M_HUFF;
}

static void dynamic(void) {
	static const UBYTE order[19] = {
		16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
	int nlen, ndist, ncode, index, symbol, len, r;

	nlen = bits(5) + 257;
	ndist = bits(5) + 1;
	ncode = bits(4) + 4;
	if (err)
		return;
	if (nlen > 286 || ndist > 30)
		goto bad;
	for (index = 0; index < ncode; index++)
		lengths[order[index]] = (short)bits(3);
	for (; index < 19; index++)
		lengths[order[index]] = 0;
	if (err)
		return;
	if (construct(&lencode, lengths, 19) != 0)
		goto bad; // the code-length code must be complete
	index = 0;
	while (index < nlen + ndist) {
		symbol = decode(&lencode);
		if (symbol < 0)
			return;
		if (symbol < 16) {
			lengths[index++] = (short)symbol;
			continue;
		}
		len = 0;
		if (symbol == 16) { // repeat the previous length 3..6 times
			if (index == 0)
				goto bad;
			len = lengths[index - 1];
			symbol = 3 + bits(2);
		} else if (symbol == 17) { // 3..10 zeros
			symbol = 3 + bits(3);
		} else { // 11..138 zeros
			symbol = 11 + bits(7);
		}
		if (err)
			return;
		if (index + symbol > nlen + ndist)
			goto bad;
		while (symbol--)
			lengths[index++] = (short)len;
	}
	if (lengths[256] == 0)
		goto bad; // no end-of-block code
	r = construct(&lencode, lengths, nlen);
	if (r < 0 || (r > 0 && nlen != lencode.count[0] + lencode.count[1]))
		goto bad; // incomplete only allowed for a single code
	r = construct(&distcode, lengths + nlen, ndist);
	if (r < 0 || (r > 0 && ndist != distcode.count[0] + distcode.count[1]))
		goto bad;
	mode = M_HUFF;
	return;
bad:
	err = FM_ERR_BADARCHIVE;
}

static void header(void) {
	int type;
	last = bits(1);
	type = bits(2);
	if (err)
		return;
	if (type == 0)
		stored();
	else if (type == 1)
		fixed();
	else if (type == 2)
		dynamic();
	else
		err = FM_ERR_BADARCHIVE;
}

// ---- stream -------------------------------------------------------------------------

int fm_inflate_begin(fm_inflate_input in, void *ctx) {
	if (!win)
		return FM_ERR_NOMEM;
	if (busy)
		return FM_ERR_INUSE;
	in_fn = in;
	in_ctx = ctx;
	ipos = ilen = 0;
	bitbuf = 0;
	bitcnt = 0;
	err = 0;
	mode = M_HEADER;
	last = 0;
	wpos = 0;
	total = 0;
	stored_left = 0;
	copy_len = copy_dist = 0;
	busy = 1;
	return 0;
}

void fm_inflate_end(void) {
	busy = 0;
}

#define PUT(ch) do { \
	UBYTE c_ = (ch); \
	out[n++] = c_; \
	win[wpos] = c_; \
	wpos = (UWORD)((wpos + 1) & WMASK); \
	total++; \
} while (0)

LONG fm_inflate_read(UBYTE *out, ULONG len) {
	ULONG n = 0;

	if (!busy)
		return FM_ERR_IO;
	while (n < len && !err) {
		if (copy_len) { // match: copy from the window
			ULONG k = copy_len;
			if (k > len - n)
				k = len - n;
			copy_len = (UWORD)(copy_len - k);
			while (k--)
				PUT(win[(wpos - copy_dist) & WMASK]);
			continue;
		}
		if (mode == M_DONE)
			break;
		if (mode == M_HEADER) {
			header();
			continue;
		}
		if (mode == M_STORED) {
			int c;
			if (!stored_left) {
				mode = last ? M_DONE : M_HEADER;
				continue;
			}
			c = nextbyte();
			if (c < 0)
				break;
			PUT((UBYTE)c);
			stored_left--;
			continue;
		}
		{ // M_HUFF: literal, end of block, or length/distance pair
			int sym = decode(&lencode), ds;
			ULONG l, d;
			if (sym < 0)
				break;
			if (sym < 256) {
				PUT((UBYTE)sym);
				continue;
			}
			if (sym == 256) {
				mode = last ? M_DONE : M_HEADER;
				continue;
			}
			sym -= 257;
			if (sym >= 29) {
				err = FM_ERR_BADARCHIVE;
				break;
			}
			l = fm_dfl_lbase[sym] + (ULONG)bits(fm_dfl_lext[sym]);
			ds = decode(&distcode);
			if (ds < 0)
				break;
			if (ds >= 30) {
				err = FM_ERR_BADARCHIVE;
				break;
			}
			d = fm_dfl_dbase[ds] + (ULONG)bits(fm_dfl_dext[ds]);
			if (err)
				break;
			if (d > total || d > WSIZE) { // reaches before the start
				err = FM_ERR_BADARCHIVE;
				break;
			}
			copy_len = (UWORD)l;
			copy_dist = (UWORD)d;
		}
	}
	if (err)
		return err;
	return (LONG)n;
}
