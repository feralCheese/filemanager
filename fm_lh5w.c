// fm_lh5w - streaming -lh5- encoder. See fm_lh5w.h.
//
// Block format (MSB first), the inverse of fm_lz5's start_block():
//   16 bits  number of commands
//   temp table  (5-bit count, 3-bit lengths with a unary escape, a 2-bit
//               zero run after the third) describing ...
//   code table  (9-bit count, lengths coded through the temp tree, with
//               zero runs as temp symbols 0/1/2)
//   offset table (4-bit count, lengths as in the temp table)
//   commands: code (0..255 literal, 256+len-3 match), and for a match the
//             offset code p = bit length of (distance - 1), then p-1 bits.
// A table with one used symbol is sent as count 0 + that symbol; its code
// is then zero bits long.
#include "support/gcc8_c_support.h"
#include "fm_lh5w.h"
#include "fm_provider.h"
#include "fm_sys.h"

#define CHUNK 4096
#define HIST 4096
#define WIN (HIST + CHUNK)
#define HBITS 12
#define HSIZE (1 << HBITS)
#define NONE 0xFFFF
#define MINMATCH 3
#define MAXMATCH 256
#define NC 510          // code alphabet
#define NT 19           // temp alphabet
#define NP 14           // offset alphabet (-lh5-: distances up to 8K)
#define PBIT 4
#define CMDS 8192       // command slots (a match takes two)
#define OBUF 512

#define HASH(p) ((UWORD)(((m->win[p] << 8) ^ (m->win[(p) + 1] << 4) \
			  ^ m->win[(p) + 2]) & (HSIZE - 1)))

struct lh5w {
	UBYTE win[WIN];
	UWORD head[HSIZE];
	UWORD cmd[CMDS];   // code, or 256+ code followed by distance - 1
	// Huffman scratch, shared by the three tables.
	UWORD freq[2 * NC];
	UWORD left[NC], right[NC];
	UWORD heap[NC + 1];
	UBYTE depth[2 * NC];
	UWORD c_freq[NC], t_freq[NT], p_freq[NP];
	UBYTE c_len[NC], t_len[NT], p_len[NP];
	UWORD c_code[NC], t_code[NT], p_code[NP];
	UBYTE obuf[OBUF];
};

static struct lh5w *m;
static fm_lh5w_output out_fn;
static void *out_ctx;
static int busy, err;
static UWORD clen, ncmd, ncmdw, olen; // chunk bytes, command slots/count
static ULONG bitbuf;                  // pending bits, MSB first at the top
static int bitcnt;

int fm_lh5w_init(void) {
	if (!m)
		m = fm_mem_alloc(sizeof(struct lh5w));
	return m ? 0 : FM_ERR_NOMEM;
}

void fm_lh5w_release(void) {
	if (m)
		fm_mem_free(m, sizeof(struct lh5w));
	m = 0;
	busy = 0;
}

// ---- bit writer ---------------------------------------------------------------

static void flush_obuf(void) {
	LONG r;

	if (olen && !err) {
		r = out_fn(out_ctx, m->obuf, olen);
		if (r < 0)
			err = (int)r;
	}
	olen = 0;
}

static void putbits(int n, ULONG v) {
	if (!n)
		return;
	bitbuf |= (v & ((1UL << n) - 1)) << (32 - bitcnt - n);
	bitcnt += n;
	while (bitcnt >= 8) {
		m->obuf[olen++] = (UBYTE)(bitbuf >> 24);
		if (olen == OBUF)
			flush_obuf();
		bitbuf <<= 8;
		bitcnt -= 8;
	}
}

// ---- Huffman code lengths -------------------------------------------------------

static void heap_down(int i, int size) {
	UWORD *h = m->heap, v = h[i];

	for (;;) {
		int c = i * 2;
		if (c > size)
			break;
		if (c < size && m->freq[h[c + 1]] < m->freq[h[c]])
			c++;
		if (m->freq[v] <= m->freq[h[c]])
			break;
		h[i] = h[c];
		i = c;
	}
	h[i] = v;
}

// Lengths (at most 16) for n symbols with frequencies f; codes in canonical
// order. Returns the number of used symbols; with fewer than two, *single
// is the symbol to send as a one-symbol table (lengths stay 0).
static int make_code(int n, const UWORD *f, UBYTE *len, UWORD *code,
		     int *single) {
	int i, size = 0, used = 0, next = n, d, maxd;
	UWORD cnt[17];
	ULONG cum = 0;

	*single = 0;
	for (i = 0; i < n; i++) {
		len[i] = 0;
		m->freq[i] = f[i];
		if (f[i]) {
			m->heap[++size] = (UWORD)i;
			*single = i;
			used++;
		}
	}
	if (used < 2)
		return used;
	for (i = size / 2; i >= 1; i--)
		heap_down(i, size);
	// Combine the two rarest until one tree is left; internal nodes are
	// numbered n.. in creation order, so a parent outnumbers its children.
	while (size > 1) {
		UWORD a = m->heap[1], b;

		m->heap[1] = m->heap[size--];
		heap_down(1, size);
		b = m->heap[1];
		m->freq[next] = (UWORD)(m->freq[a] + m->freq[b]);
		m->left[next - n] = a;
		m->right[next - n] = b;
		m->heap[1] = (UWORD)next++;
		heap_down(1, size);
	}
	m->depth[next - 1] = 0;
	for (i = next - 1; i >= n; i--) {
		UBYTE dd = (UBYTE)(m->depth[i] < 255 ? m->depth[i] + 1 : 255);
		m->depth[m->left[i - n]] = dd;
		m->depth[m->right[i - n]] = dd;
	}
	// Limit to 16 bits (LHa's make_len): clamp, then restore the Kraft
	// sum by deepening the shallowest codes that can give room.
	for (i = 0; i <= 16; i++)
		cnt[i] = 0;
	for (i = 0; i < n; i++)
		if (f[i])
			cnt[m->depth[i] > 16 ? 16 : m->depth[i]]++;
	for (i = 1; i <= 16; i++)
		cum += (ULONG)cnt[i] << (16 - i);
	while (cum > (1UL << 16)) {
		cnt[16]--;
		for (i = 15; i > 0; i--)
			if (cnt[i]) {
				cnt[i]--;
				cnt[i + 1] += 2;
				break;
			}
		cum--;
	}
	// Hand the lengths out again, shallowest original depth first.
	maxd = 0;
	for (i = 0; i < n; i++)
		if (f[i] && m->depth[i] > maxd)
			maxd = m->depth[i];
	d = 1;
	for (i = 1; i <= maxd && d <= 16; i++) {
		int s;
		for (s = 0; s < n; s++) {
			if (!f[s] || m->depth[s] != i)
				continue;
			while (d <= 16 && cnt[d] == 0)
				d++;
			if (d > 16)
				break;
			len[s] = (UBYTE)d;
			cnt[d]--;
		}
	}
	// Canonical codes: by length, then by symbol.
	{
		UWORD c = 0;
		for (d = 1; d <= 16; d++) {
			for (i = 0; i < n; i++)
				if (len[i] == d)
					code[i] = c++;
			c = (UWORD)(c << 1);
		}
	}
	return used;
}

// ---- table output -----------------------------------------------------------------

// Temp/offset table lengths: 3 bits, 7+ as "111" + (len-7) ones + a zero.
static void put_pt_len(const UBYTE *len, int n, int nbit, int special) {
	int i = 0;

	while (n > 0 && len[n - 1] == 0)
		n--;
	putbits(nbit, (ULONG)n);
	while (i < n) {
		int k = len[i++];
		if (k <= 6)
			putbits(3, (ULONG)k);
		else
			putbits(k - 3, (1UL << (k - 3)) - 2);
		if (i == special) {
			while (i < 6 && i < n && len[i] == 0)
				i++;
			putbits(2, (ULONG)(i - 3));
		}
	}
}

#define PUT_T(s) putbits(m->t_len[s], m->t_code[s])

static void count_t_freq(int n) {
	int i = 0;

	for (; i < NT; i++)
		m->t_freq[i] = 0;
	i = 0;
	while (i < n) {
		int k = m->c_len[i++];
		if (k == 0) {
			int count = 1;
			while (i < n && m->c_len[i] == 0) {
				i++;
				count++;
			}
			if (count <= 2)
				m->t_freq[0] = (UWORD)(m->t_freq[0] + count);
			else if (count <= 18)
				m->t_freq[1]++;
			else if (count == 19) {
				m->t_freq[0]++;
				m->t_freq[1]++;
			} else
				m->t_freq[2]++;
		} else {
			m->t_freq[k + 2]++;
		}
	}
}

static void put_c_len(int n) {
	int i = 0;

	putbits(9, (ULONG)n);
	while (i < n) {
		int k = m->c_len[i++];
		if (k == 0) {
			int count = 1;
			while (i < n && m->c_len[i] == 0) {
				i++;
				count++;
			}
			if (count <= 2) {
				while (count--)
					PUT_T(0);
			} else if (count <= 18) {
				PUT_T(1);
				putbits(4, (ULONG)(count - 3));
			} else if (count == 19) {
				PUT_T(0);
				PUT_T(1);
				putbits(4, 15);
			} else {
				PUT_T(2);
				putbits(9, (ULONG)(count - 20));
			}
		} else {
			PUT_T(k + 2);
		}
	}
}

static int bitlen(ULONG v) {
	int n = 0;
	while (v) {
		n++;
		v >>= 1;
	}
	return n;
}

// Write the commands collected so far as one block.
static void put_block(void) {
	int i, single, n;
	UWORD *c = m->cmd, *end = m->cmd + ncmdw;

	if (!ncmd)
		return;
	for (i = 0; i < NC; i++)
		m->c_freq[i] = 0;
	for (i = 0; i < NP; i++)
		m->p_freq[i] = 0;
	while (c < end) {
		UWORD code = *c++;
		m->c_freq[code]++;
		if (code >= 256)
			m->p_freq[bitlen(*c++)]++;
	}
	putbits(16, ncmd);
	if (make_code(NC, m->c_freq, m->c_len, m->c_code, &single) < 2) {
		putbits(5, 0); // temp table: unused
		putbits(5, 0);
		putbits(9, 0); // code table: one symbol
		putbits(9, (ULONG)single);
	} else {
		n = NC;
		while (n > 0 && m->c_len[n - 1] == 0)
			n--;
		count_t_freq(n);
		if (make_code(NT, m->t_freq, m->t_len, m->t_code, &single) < 2) {
			putbits(5, 0);
			putbits(5, (ULONG)single);
		} else {
			put_pt_len(m->t_len, NT, 5, 3);
		}
		put_c_len(n);
	}
	if (make_code(NP, m->p_freq, m->p_len, m->p_code, &single) < 2) {
		putbits(PBIT, 0);
		putbits(PBIT, (ULONG)single);
	} else {
		put_pt_len(m->p_len, NP, PBIT, -1);
	}
	for (c = m->cmd; c < end;) {
		UWORD code = *c++;
		putbits(m->c_len[code], m->c_code[code]);
		if (code >= 256) {
			UWORD d = *c++;
			int p = bitlen(d);
			putbits(m->p_len[p], m->p_code[p]);
			if (p > 1)
				putbits(p - 1, d);
		}
	}
	ncmd = ncmdw = 0;
}

// ---- LZ77 ---------------------------------------------------------------------------

static void chunk(void) {
	UWORD p = HIST, end = (UWORD)(HIST + clen);

	while (p < end) {
		UWORD len = 0, dist = 0;

		if (p + 2 < end) {
			UWORD h = HASH(p), c = m->head[h];
			m->head[h] = p;
			if (c != NONE) {
				const UBYTE *a = m->win + c, *b = m->win + p;
				UWORD max = (UWORD)(end - p), l = 0;
				if (max > MAXMATCH)
					max = MAXMATCH;
				while (l < max && a[l] == b[l])
					l++;
				if (l >= MINMATCH) {
					len = l;
					dist = (UWORD)(p - c);
				}
			}
		}
		if (len) {
			UWORD q;
			m->cmd[ncmdw++] = (UWORD)(256 + len - MINMATCH);
			m->cmd[ncmdw++] = (UWORD)(dist - 1);
			for (q = (UWORD)(p + 1); q < p + len && q + 2 < end; q++)
				m->head[HASH(q)] = q;
			p = (UWORD)(p + len);
		} else {
			m->cmd[ncmdw++] = m->win[p];
			p++;
		}
		ncmd++;
	}
}

static void slide(void) {
	int i;

	memcpy(m->win, m->win + HIST, HIST);
	for (i = 0; i < HSIZE; i++) {
		UWORD h = m->head[i];
		m->head[i] = (h != NONE && h >= HIST) ? (UWORD)(h - HIST) : NONE;
	}
	clen = 0;
}

int fm_lh5w_begin(fm_lh5w_output out, void *ctx) {
	if (!m)
		return FM_ERR_NOMEM;
	if (busy)
		return FM_ERR_INUSE;
	out_fn = out;
	out_ctx = ctx;
	memset(m->head, 0xFF, sizeof(m->head)); // all NONE
	clen = ncmd = ncmdw = olen = 0;
	bitbuf = 0;
	bitcnt = 0;
	err = 0;
	busy = 1;
	return 0;
}

int fm_lh5w_write(const UBYTE *buf, ULONG len) {
	if (!busy)
		return FM_ERR_IO;
	while (len && !err) {
		ULONG k = CHUNK - clen;
		if (k > len)
			k = len;
		memcpy(m->win + HIST + clen, buf, k);
		clen = (UWORD)(clen + k);
		buf += k;
		len -= k;
		if (clen == CHUNK) {
			chunk();
			slide();
			// A chunk needs at most CHUNK slots: room for another?
			if (ncmdw > CMDS - CHUNK)
				put_block();
		}
	}
	return err;
}

int fm_lh5w_end(void) {
	int r;

	if (!busy)
		return FM_ERR_IO;
	if (!err) {
		if (clen)
			chunk();
		put_block();
		if (bitcnt)
			putbits(8 - bitcnt, 0); // pad the last byte
		flush_obuf();
	}
	r = err;
	busy = 0;
	return r;
}

void fm_lh5w_abort(void) {
	busy = 0;
}
