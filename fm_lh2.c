// fm_lh2 - LHA -lh2- / -lh3- decoders. See fm_lh2.h.
//
// The -lh2- part is LHa for UNIX's dhuf.c, kept line for line (names,
// update order, even the reuse of variables): an adaptive Huffman tree in
// one node table for both alphabets - codes at 0..(2*286-2) under ROOT_C,
// offsets from ROOT_P up - with nodes of equal frequency grouped into
// "blocks" (edge[] = leader, stock[] = free block numbers).
#include "fm_lh2.h"
#include "fm_provider.h"
#include "support/gcc8_c_support.h"

#define LEAF 0x8000     // fm_tree_* leaf flag
#define RING 8192       // both methods: 2^13 history
#define N_CHAR 314      // 256 + 60 - THRESHOLD + 1 (dhuf.c, as for -lh1-)
#define TREESIZE_C (N_CHAR * 2)
#define ROOT_C 0
#define ROOT_P TREESIZE_C
#define N_MAX 286       // -lh2-/-lh3- code alphabet
#define N1 286          // shuf.c: -lh3- code alphabet
#define NP3 128         // shuf.c: 8K / 64 offset bands

#define D (s->u.d)

// ---- -lh2- (dhuf.c) -----------------------------------------------------------

static void start_c_dyn(struct fm_lh2 *s) {
	int i, j, f;

	// n_max 286 < 256 + 256 - 3 + 1: the last code carries 8 extra bits
	D.n1 = N_MAX - 1;
	for (i = 0; i < TREESIZE_C; i++) {
		D.stock[i] = (WORD)i;
		D.block[i] = 0;
	}
	for (i = 0, j = N_MAX * 2 - 2; i < N_MAX; i++, j--) {
		D.freq[j] = 1;
		D.child[j] = (WORD)~i;
		D.s_node[i] = (WORD)j;
		D.block[j] = 1;
	}
	D.avail = 2;
	D.edge[1] = N_MAX - 1;
	i = N_MAX * 2 - 2;
	while (j >= 0) {
		f = D.freq[j] = (UWORD)(D.freq[i] + D.freq[i - 1]);
		D.child[j] = (WORD)i;
		D.parent[i] = D.parent[i - 1] = (WORD)j;
		if (f == D.freq[j + 1])
			D.edge[D.block[j] = D.block[j + 1]] = (WORD)j;
		else
			D.edge[D.block[j] = D.stock[D.avail++]] = (WORD)j;
		i -= 2;
		j--;
	}
}

static void start_p_dyn(struct fm_lh2 *s) {
	D.freq[ROOT_P] = 1;
	D.child[ROOT_P] = (WORD)~N_CHAR;
	D.s_node[N_CHAR] = ROOT_P;
	D.edge[D.block[ROOT_P] = D.stock[D.avail++]] = ROOT_P;
	D.most_p = ROOT_P;
	D.total_p = 0;
	D.nn = RING;
	D.nextcount = 64;
}

static void reconst(struct fm_lh2 *s, int start, int end) {
	int i, j, k, l, b = 0;
	unsigned int f, g;

	for (i = j = start; i < end; i++) {
		if ((k = D.child[i]) < 0) {
			D.freq[j] = (UWORD)((D.freq[i] + 1) / 2);
			D.child[j] = (WORD)k;
			j++;
		}
		if (D.edge[b = D.block[i]] == i)
			D.stock[--D.avail] = (WORD)b;
	}
	j--;
	i = end - 1;
	l = end - 2;
	while (i >= start) {
		while (i >= l) {
			D.freq[i] = D.freq[j];
			D.child[i] = D.child[j];
			i--, j--;
		}
		f = (unsigned int)D.freq[l] + D.freq[l + 1];
		for (k = start; f < D.freq[k]; k++)
			;
		while (j >= k) {
			D.freq[i] = D.freq[j];
			D.child[i] = D.child[j];
			i--, j--;
		}
		D.freq[i] = (UWORD)f;
		D.child[i] = (WORD)(l + 1);
		i--;
		l -= 2;
	}
	f = 0;
	for (i = start; i < end; i++) {
		if ((j = D.child[i]) < 0)
			D.s_node[~j] = (WORD)i;
		else
			D.parent[j] = D.parent[j - 1] = (WORD)i;
		if ((g = D.freq[i]) == f) {
			D.block[i] = (WORD)b;
		} else {
			D.edge[b = D.block[i] = D.stock[D.avail++]] = (WORD)i;
			f = g;
		}
	}
}

static int swap_inc(struct fm_lh2 *s, int p) {
	int b, q, r, t;

	b = D.block[p];
	if ((q = D.edge[b]) != p) { // swap for leader
		r = D.child[p];
		t = D.child[q];
		D.child[p] = (WORD)t;
		D.child[q] = (WORD)r;
		if (r >= 0)
			D.parent[r] = D.parent[r - 1] = (WORD)q;
		else
			D.s_node[~r] = (WORD)q;
		if (t >= 0)
			D.parent[t] = D.parent[t - 1] = (WORD)p;
		else
			D.s_node[~t] = (WORD)p;
		p = q;
		goto adjust;
	} else if (b == D.block[p + 1]) {
adjust:
		D.edge[b]++;
		if (++D.freq[p] == D.freq[p - 1])
			D.block[p] = D.block[p - 1];
		else
			D.edge[D.block[p] = D.stock[D.avail++]] = (WORD)p;
	} else if (++D.freq[p] == D.freq[p - 1]) {
		D.stock[--D.avail] = (WORD)b; // delete block
		D.block[p] = D.block[p - 1];
	}
	return D.parent[p];
}

static void update_c(struct fm_lh2 *s, int p) {
	int q;

	if (D.freq[ROOT_C] == 0x8000)
		reconst(s, 0, N_MAX * 2 - 1);
	D.freq[ROOT_C]++;
	q = D.s_node[p];
	do {
		q = swap_inc(s, q);
	} while (q != ROOT_C);
}

static void update_p(struct fm_lh2 *s, int p) {
	int q;

	if (D.total_p == 0x8000) {
		reconst(s, ROOT_P, D.most_p + 1);
		D.total_p = D.freq[ROOT_P];
		D.freq[ROOT_P] = 0xffff;
	}
	q = D.s_node[p + N_CHAR];
	while (q != ROOT_P)
		q = swap_inc(s, q);
	D.total_p++;
}

static void make_new_node(struct fm_lh2 *s, int p) {
	int q, r;

	r = D.most_p + 1;
	q = r + 1;
	D.s_node[~(D.child[r] = D.child[D.most_p])] = (WORD)r;
	D.child[q] = (WORD)~(p + N_CHAR);
	D.child[D.most_p] = (WORD)q;
	D.freq[r] = D.freq[D.most_p];
	D.freq[q] = 0;
	D.block[r] = D.block[D.most_p];
	if (D.most_p == ROOT_P) {
		D.freq[ROOT_P] = 0xffff;
		D.edge[D.block[ROOT_P]]++;
	}
	D.parent[r] = D.parent[q] = D.most_p;
	D.edge[D.block[q] = D.stock[D.avail++]] = D.s_node[p + N_CHAR] =
		D.most_p = (WORD)q;
	update_p(s, p);
}

// Walk from root (child[] of a node holds its children at c and c - 1; a
// 1 bit takes c - 1; leaves are ~symbol). -1 when the bits run out.
static int walk(struct fm_lh2 *s, int root) {
	int c = D.child[root], steps = 0;

	while (c > 0) {
		int bit = fm_bits_get(&s->in, 1);
		if (bit < 0 || ++steps > FM_LH2_TREE)
			return -1;
		c = D.child[c - bit];
	}
	return ~c;
}

static int decode_c_dyn(struct fm_lh2 *s) {
	int c = walk(s, ROOT_C);

	if (c < 0 || c >= N_MAX)
		return -1;
	update_c(s, c);
	if (c == D.n1) {
		int x = fm_bits_get(&s->in, 8);
		if (x < 0)
			return -1;
		c += x;
	}
	return c;
}

static int decode_p_dyn(struct fm_lh2 *s) {
	int c, low;

	while (s->count > D.nextcount) {
		make_new_node(s, (int)(D.nextcount / 64));
		if ((D.nextcount += 64) >= D.nn)
			D.nextcount = 0xFFFFFFFFUL;
	}
	c = walk(s, ROOT_P);
	if (c < 0)
		return -1;
	c -= N_CHAR;
	if (c < 0 || c >= NP3)
		return -1;
	update_p(s, c);
	low = fm_bits_get(&s->in, 6);
	return low < 0 ? -1 : (c << 6) + low;
}

// ---- -lh3- (shuf.c) -------------------------------------------------------------

// The built-in "8K buf" offset table (fixed[1]): lengths 2, 4 x2, 5 x3,
// 6 x7, 7 x18, 8 x47, 9 x50 for the 128 bands.
static void ready_made(struct fm_lh2 *s) {
	static const UBYTE fixed[] = { 2, 0x01, 0x01, 0x03, 0x06, 0x0D, 0x1F,
				       0x4E, 0 };
	const UBYTE *tbl = fixed;
	int i, j = *tbl++;

	for (i = 0; i < NP3; i++) {
		while (*tbl == i) {
			j++;
			tbl++;
		}
		s->u.s.pt_len[i] = (UBYTE)j;
	}
}

static void tree_clear(UWORD *t, int n) {
	while (n-- > 0)
		*t++ = LEAF;
}

static int read_block(struct fm_lh2 *s) {
	struct fm_bits *b = &s->in;
	int i, x, single = -1;

	x = fm_bits_get(b, 16);
	if (x < 0)
		return -1;
	s->u.s.blocksize = (UWORD)x;
	// Code lengths: a flag bit, then 4 bits + 1. Three 1s first mean one
	// code only, which then takes no bits at all.
	for (i = 0; i < N1;) {
		int f = fm_bits_get(b, 1);
		if (f < 0)
			return -1;
		if (f) {
			x = fm_bits_get(b, 4);
			if (x < 0)
				return -1;
			s->u.s.c_len[i] = (UBYTE)(x + 1);
		} else {
			s->u.s.c_len[i] = 0;
		}
		if (++i == 3 && s->u.s.c_len[0] == 1 && s->u.s.c_len[1] == 1
		    && s->u.s.c_len[2] == 1) {
			single = fm_bits_get(b, 9);
			if (single < 0)
				return -1;
			break;
		}
	}
	tree_clear(s->u.s.ctree, N1 * 2);
	if (single >= 0)
		s->u.s.ctree[0] = (UWORD)(single | LEAF);
	else if (!fm_tree_build(s->u.s.ctree, N1 * 2, s->u.s.c_len, N1))
		return -1;
	// Offset lengths: sent (4 bits each, three 1s = one band only) or
	// the built-in table.
	single = -1;
	x = fm_bits_get(b, 1);
	if (x < 0)
		return -1;
	if (x) {
		for (i = 0; i < NP3;) {
			x = fm_bits_get(b, 4);
			if (x < 0)
				return -1;
			s->u.s.pt_len[i] = (UBYTE)x;
			if (++i == 3 && s->u.s.pt_len[0] == 1
			    && s->u.s.pt_len[1] == 1 && s->u.s.pt_len[2] == 1) {
				single = fm_bits_get(b, 7);
				if (single < 0)
					return -1;
				break;
			}
		}
	} else {
		ready_made(s);
	}
	tree_clear(s->u.s.ptree, NP3 * 2);
	if (single >= 0)
		s->u.s.ptree[0] = (UWORD)(single | LEAF);
	else if (!fm_tree_build(s->u.s.ptree, NP3 * 2, s->u.s.pt_len, NP3))
		return -1;
	return 0;
}

static int decode_c_st0(struct fm_lh2 *s) {
	int j;

	if (s->u.s.blocksize == 0 && read_block(s))
		return -1;
	s->u.s.blocksize--;
	j = fm_tree_read(&s->in, s->u.s.ctree);
	if (j == N1 - 1) {
		int x = fm_bits_get(&s->in, 8);
		if (x < 0)
			return -1;
		j += x;
	}
	return j;
}

static int decode_p_st0(struct fm_lh2 *s) {
	int j = fm_tree_read(&s->in, s->u.s.ptree), low;

	if (j < 0)
		return -1;
	low = fm_bits_get(&s->in, 6);
	return low < 0 ? -1 : (j << 6) + low;
}

// ---- decode loop (slide.c decode()) -------------------------------------------------

void fm_lh2_begin(struct fm_lh2 *s, fm_lz5_src src, void *ctx, int lh3) {
	memset(s, 0, sizeof(*s)); // dhuf.c's tables start zeroed (static)
	fm_bits_init(&s->in, src, ctx);
	memset(s->ring, ' ', RING);
	s->lh3 = (UBYTE)lh3;
	if (!lh3) {
		start_c_dyn(s);
		start_p_dyn(s);
	}
}

int fm_lh2_run(struct fm_lh2 *s, UBYTE *dst, ULONG want) {
	ULONG n = 0;

	while (n < want) {
		int c;

		if (s->copyleft) {
			UWORD pos = s->copypos;

			while (s->copyleft && n < want) {
				UBYTE b = s->ring[pos];
				pos = (UWORD)((pos + 1) & (RING - 1));
				dst[n++] = b;
				s->ring[s->ringpos] = b;
				s->ringpos = (UWORD)((s->ringpos + 1) & (RING - 1));
				s->count++;
				s->copyleft--;
			}
			s->copypos = pos;
			continue;
		}
		if (s->in.err < 0)
			return n > 0 && s->in.err == FM_ERR_BADARCHIVE
			       ? (int)n : s->in.err;
		c = s->lh3 ? decode_c_st0(s) : decode_c_dyn(s);
		if (c < 0) {
			if (n > 0)
				return (int)n; // the size check decides
			return s->in.err < 0 ? s->in.err : FM_ERR_BADARCHIVE;
		}
		if (c < 256) {
			dst[n++] = (UBYTE)c;
			s->ring[s->ringpos] = (UBYTE)c;
			s->ringpos = (UWORD)((s->ringpos + 1) & (RING - 1));
			s->count++;
		} else {
			// Length c - 253, distance p + 1 (decode_count is the
			// output before this match, which decode_p_dyn uses).
			int p = s->lh3 ? decode_p_st0(s) : decode_p_dyn(s);
			if (p < 0) {
				if (s->in.err >= 0)
					s->in.err = FM_ERR_BADARCHIVE;
				return n > 0 ? (int)n : s->in.err;
			}
			s->copypos = (UWORD)((s->ringpos - p - 1) & (RING - 1));
			s->copyleft = (UWORD)(c - 253);
		}
	}
	return (int)n;
}
