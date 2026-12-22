// fm_lz5 - LHA LZHUF decoder (-lh4-/-lh5-/-lh6-/-lh7-/-lhx-) and the
// shared bit reader. See fm_lz5.h.
//
// Structure follows lhasa's lh_new_decoder.c; every loop is bounded, so
// corrupt input fails cleanly instead of running away.
#include "fm_lz5.h"
#include "fm_provider.h" // FM_ERR_* codes

#define LEAF 0x8000 // leaf flag in a UWORD tree node (tree_decode.c)

#define NUM_CODES 510 // literal/match alphabet: 0..255 lits, 256..509 len
#define MAX_TEMP 31   // codes in the table describing the code table
#define MAX_OFF 31    // codes in the offset tree

// ---- bit reader (bit_stream_reader.c) ---------------------------------------

void fm_bits_init(struct fm_bits *b, fm_lz5_src src, void *ctx) {
	b->src = src;
	b->ctx = ctx;
	b->cache = 0;
	b->nbits = 0;
	b->err = 0;
}

// Refill the cache below its live bits, up to 4 bytes per source call.
// A source that ends mid-command means corrupt (or truncated) data.
int fm_bits_fill(struct fm_bits *b, int n) {
	while (b->nbits < n) {
		UBYTE buf[4];
		int want = (32 - b->nbits) >> 3, r, i;

		if (b->err < 0)
			return -1;
		r = b->src(b->ctx, buf, (ULONG)want);
		if (r <= 0) {
			b->err = r < 0 ? r : FM_ERR_BADARCHIVE;
			return -1;
		}
		if (r > want)
			r = want;
		for (i = 0; i < r; i++) {
			b->cache |= (ULONG)buf[i] << (24 - b->nbits);
			b->nbits += 8;
		}
	}
	return 0;
}

int fm_bits_get(struct fm_bits *b, int n) {
	ULONG v;

	if (b->nbits < n && fm_bits_fill(b, n))
		return -1;
	v = b->cache >> (32 - n);
	b->cache <<= n;
	b->nbits -= n;
	return (int)v;
}

int fm_bits_peek(struct fm_bits *b, int n) {
	if (b->nbits < n && fm_bits_fill(b, n))
		return -1;
	return (int)(b->cache >> (32 - n));
}

// ---- binary decode tree (tree_decode.c) -------------------------------------

static void tree_init(UWORD *t, int n) {
	for (; n > 0; n--)
		*t++ = LEAF;
}

// Turn every pending queue entry [pos, end) into a two-child node whose
// children join the queue. 0 if the array would overflow: the lengths
// describe a deeper tree than fits, so the stream is corrupt.
static int tree_expand(UWORD *t, unsigned int tree_len, unsigned int *pos,
		       unsigned int *alloc, unsigned int end) {
	if (*alloc + (*alloc - *pos) * 2 > tree_len)
		return 0;
	while (*pos < end) {
		t[(*pos)++] = (UWORD)*alloc;
		*alloc += 2;
	}
	return 1;
}

// Build a tree from n code lengths (0 = unused). Leaves of each depth take
// the leftmost free slots in symbol order: canonical Huffman codes.
int fm_tree_build(UWORD *t, unsigned int tree_len, const UBYTE *lengths,
		      int n) {
	unsigned int pos = 0, alloc = 1;
	int len, remain = 1;

	for (len = 1; remain && len <= 16; len++) {
		int i;

		if (!tree_expand(t, tree_len, &pos, &alloc, alloc))
			return 0;
		for (i = 0, remain = 0; i < n; i++) {
			if (lengths[i] == len) {
				if (pos >= alloc)
					return 0; // more leaves than slots
				t[pos++] = (UWORD)(i | LEAF);
			} else if (lengths[i] > len) {
				remain = 1;
			}
		}
	}
	return remain ? 0 : 1;
}

// Walk the tree one bit at a time; the leaf symbol, or -1 on error.
int fm_tree_read(struct fm_bits *b, const UWORD *t) {
	UWORD node = t[0];

	while (!(node & LEAF)) {
		if (b->nbits == 0 && fm_bits_fill(b, 1))
			return -1;
		node = t[node + (UWORD)(b->cache >> 31)];
		b->cache <<= 1;
		b->nbits--;
	}
	return node & ~LEAF;
}

// ---- block header (lh_new_decoder.c) ----------------------------------------

// A length in the temp and offset tables: 3 bits; 7 extends with further
// 1 bits up to and including a terminating 0 bit ("111 1 0" = 8). Deeper
// than 16 is corrupt.
static int read_len(struct fm_bits *b) {
	int len = fm_bits_get(b, 3);

	if (len == 7) {
		for (;;) {
			int bit = fm_bits_get(b, 1);

			if (bit < 0)
				return -1;
			if (bit == 0)
				break;
			if (++len > 16)
				return -1;
		}
	}
	return len;
}

// A single-symbol table: no bits are read for it at all.
static int read_single(struct fm_bits *b, UWORD *t, int width) {
	int code = fm_bits_get(b, width);

	if (code < 0)
		return -1;
	t[0] = (UWORD)(code | LEAF);
	return 0;
}

// Temp tree (describes the code table), then the code table through it.
// Temp symbols 0..2 are runs of unused codes; 3.. are lengths 1...
static int read_code_tables(struct fm_lz5 *s) {
	struct fm_bits *b = &s->in;
	int n = fm_bits_get(b, 5), i = 0;

	if (n < 0)
		return -1;
	if (n == 0) {
		if (read_single(b, s->temp, 5))
			return -1;
	} else {
		if (n > MAX_TEMP)
			return -1;
		for (; i < n; i++) {
			int len = read_len(b), k;

			if (len < 0)
				return -1;
			s->lengths[i] = (UBYTE)len;
			if (i == 2) { // after the third length: 2-bit zero run
				k = fm_bits_get(b, 2);
				if (k < 0)
					return -1;
				for (; k > 0 && i + 1 < n; k--)
					s->lengths[++i] = 0;
			}
		}
		if (!fm_tree_build(s->temp, MAX_TEMP * 2, s->lengths, n))
			return -1;
	}

	n = fm_bits_get(b, 9);
	if (n < 0)
		return -1;
	if (n == 0)
		return read_single(b, s->code, 9);
	if (n > NUM_CODES)
		return -1;
	i = 0;
	while (i < n) {
		int sym = fm_tree_read(b, s->temp), k;

		if (sym < 0)
			return -1;
		if (sym > 2) {
			s->lengths[i++] = (UBYTE)(sym - 2);
			continue;
		}
		if (sym == 0) {
			k = 1;
		} else {
			k = fm_bits_get(b, sym == 1 ? 4 : 9);
			if (k < 0)
				return -1;
			k += sym == 1 ? 3 : 20;
		}
		for (; k > 0 && i < n; k--)
			s->lengths[i++] = 0;
	}
	return fm_tree_build(s->code, NUM_CODES * 2, s->lengths, n) ? 0 : -1;
}

static int read_offset_table(struct fm_lz5 *s) {
	struct fm_bits *b = &s->in;
	int n = fm_bits_get(b, s->offbits), i;

	if (n < 0)
		return -1;
	if (n == 0)
		return read_single(b, s->off, s->offbits);
	if (n > MAX_OFF)
		return -1;
	for (i = 0; i < n; i++) {
		int len = read_len(b);

		if (len < 0)
			return -1;
		s->lengths[i] = (UBYTE)len;
	}
	return fm_tree_build(s->off, MAX_OFF * 2, s->lengths, n) ? 0 : -1;
}

static int start_block(struct fm_lz5 *s) {
	int n = fm_bits_get(&s->in, 16); // command count

	if (n < 0 || read_code_tables(s) || read_offset_table(s))
		return -1;
	s->cmdleft = (UWORD)n;
	s->started = 1;
	return 0;
}

// ---- entry loop ---------------------------------------------------------------

int fm_lz5_run(struct fm_lz5 *s, UBYTE *dst, ULONG want) {
	ULONG n = 0;

	while (n < want) {
		int sym;

		if (s->in.err < 0)
			return s->in.err;
		if (s->copyleft) { // a match, possibly left over from last call
			ULONG k = want - n, pos = s->copypos;
			UBYTE *ring = s->ring;

			if (k > s->copyleft)
				k = s->copyleft;
			s->copyleft = (UWORD)(s->copyleft - k);
			while (k--) {
				UBYTE c = ring[pos];

				pos = (pos + 1) & s->ringmask;
				dst[n++] = c;
				ring[s->ringpos] = c;
				s->ringpos = (s->ringpos + 1) & s->ringmask;
			}
			s->copypos = pos;
			continue;
		}
		while (s->cmdleft == 0) {
			if (start_block(s)) {
				// Clean end: every byte so far is good; the
				// caller decides from the entry size.
				if (n > 0)
					return (int)n;
				return s->in.err < 0 ? s->in.err
						     : FM_ERR_BADARCHIVE;
			}
		}
		s->cmdleft--;
		sym = fm_tree_read(&s->in, s->code);
		if (sym < 0)
			return s->in.err < 0 ? s->in.err : FM_ERR_BADARCHIVE;
		if (sym < 256) {
			dst[n++] = (UBYTE)sym;
			s->ring[s->ringpos] = (UBYTE)sym;
			s->ringpos = (s->ringpos + 1) & s->ringmask;
		} else {
			// Match: offset code p, then p-1 extra bits.
			// Distance = d + 1 back from the write position.
			int p = fm_tree_read(&s->in, s->off);
			ULONG d = 0;

			if (p < 0)
				return s->in.err < 0 ? s->in.err
						     : FM_ERR_BADARCHIVE;
			if (p > s->ringbits)
				return s->in.err = FM_ERR_BADARCHIVE;
			if (p >= 2) {
				int extra = fm_bits_get(&s->in, p - 1);
				if (extra < 0)
					return s->in.err;
				d = (1UL << (p - 1)) + (ULONG)extra;
			} else {
				d = (ULONG)p;
			}
			s->copypos = (s->ringpos - d - 1) & s->ringmask;
			s->copyleft = (UWORD)(sym - 256 + 3);
		}
	}
	return (int)n;
}

void fm_lz5_begin(struct fm_lz5 *s, fm_lz5_src src, void *ctx, UBYTE *ring,
		  int ringbits, int offbits) {
	ULONG i, n = 1UL << ringbits;

	fm_bits_init(&s->in, src, ctx);
	s->ring = ring;
	s->ringmask = n - 1;
	s->ringpos = 0;
	s->copypos = 0;
	s->copyleft = 0;
	s->cmdleft = 0;
	s->ringbits = (UBYTE)ringbits;
	s->offbits = (UBYTE)offbits;
	s->started = 0;
	for (i = 0; i < n; i++)
		ring[i] = 0x20;
	tree_init(s->code, NUM_CODES * 2);
	tree_init(s->temp, MAX_TEMP * 2);
	tree_init(s->off, MAX_OFF * 2);
}
