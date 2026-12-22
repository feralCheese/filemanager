// fm_deflate - memory-lean streaming DEFLATE compressor. See fm_deflate.h.
//
// Window layout: win[0..HIST) holds the previous block (match history),
// win[HIST..HIST+blen) the block being filled. When a block is full it is
// coded, then the window slides by one block and the hash heads are moved
// with it (heads into the dropped history become NONE).
#include "support/gcc8_c_support.h"
#include "fm_deflate.h"
#include "fm_inflate.h" // shared length/distance tables
#include "fm_provider.h"
#include "fm_sys.h"

#define BLK 4096
#define HIST 4096 // must equal BLK: the slide is one memcpy
#define WIN (HIST + BLK)
#define HBITS 11
#define HSIZE (1 << HBITS)
#define OUTBUF (BLK + 64) // a block that needs more is stored anyway
#define NONE 0xFFFF
#define MAXMATCH 258

#define HASH(p) ((UWORD)(((win[p] << 6) ^ (win[(p) + 1] << 3) ^ win[(p) + 2]) \
			  & (HSIZE - 1)))

static UBYTE *win, *obuf; // from FM_POOL_ARCHIVE
static UWORD *head;       // last position per hash, NONE = empty
static UWORD lit_code[288]; // fixed literal/length codes, bit-reversed
static UBYTE lit_len[288];
static fm_deflate_output out_fn;
static void *out_ctx;
static int busy, err, overflow;
static UWORD blen, olen;
static ULONG bitbuf; // pending bits, LSB first
static int bitcnt;

static UWORD rev(UWORD code, int len) {
	UWORD r = 0;
	while (len--) {
		r = (UWORD)((r << 1) | (code & 1));
		code >>= 1;
	}
	return r;
}

int fm_deflate_init(void) {
	int s;

	if (win)
		return 1;
	win = fm_pool_alloc(FM_POOL_ARCHIVE, WIN);
	head = fm_pool_alloc(FM_POOL_ARCHIVE, HSIZE * sizeof(UWORD));
	obuf = fm_pool_alloc(FM_POOL_ARCHIVE, OUTBUF);
	if (!win || !head || !obuf) {
		win = 0;
		return 0;
	}
	// RFC 1951 3.2.6 fixed codes; Huffman codes go out MSB first, the
	// bit writer is LSB first, hence reversed.
	for (s = 0; s < 288; s++) {
		UWORD code;
		int len;
		if (s < 144) {
			code = (UWORD)(0x30 + s);
			len = 8;
		} else if (s < 256) {
			code = (UWORD)(0x190 + s - 144);
			len = 9;
		} else if (s < 280) {
			code = (UWORD)(s - 256);
			len = 7;
		} else {
			code = (UWORD)(0xC0 + s - 280);
			len = 8;
		}
		lit_code[s] = rev(code, len);
		lit_len[s] = (UBYTE)len;
	}
	return 1;
}

static void putbits(ULONG v, int n) {
	bitbuf |= v << bitcnt;
	bitcnt += n;
	while (bitcnt >= 8) {
		if (olen < OUTBUF)
			obuf[olen++] = (UBYTE)bitbuf;
		else
			overflow = 1;
		bitbuf >>= 8;
		bitcnt -= 8;
	}
}

static void emit(const UBYTE *buf, ULONG n) {
	LONG r;
	if (err || !n)
		return;
	r = out_fn(out_ctx, buf, n);
	if (r < 0)
		err = (int)r;
}

static void put_match(UWORD len, UWORD dist) {
	int i = 28, j = 29;
	while (fm_dfl_lbase[i] > len)
		i--;
	putbits(lit_code[257 + i], lit_len[257 + i]);
	if (fm_dfl_lext[i])
		putbits((ULONG)(len - fm_dfl_lbase[i]), fm_dfl_lext[i]);
	while (fm_dfl_dbase[j] > dist)
		j--;
	putbits(rev((UWORD)j, 5), 5); // fixed distance codes: 5 bits
	if (fm_dfl_dext[j])
		putbits((ULONG)(dist - fm_dfl_dbase[j]), fm_dfl_dext[j]);
}

// Code the current block as one fixed-Huffman block, or as a stored block
// if that would be smaller.
static void block(int final) {
	ULONG start_buf = bitbuf;
	int start_cnt = bitcnt;
	UWORD p = HIST, end = (UWORD)(HIST + blen);

	olen = 0;
	overflow = 0;
	putbits((ULONG)final, 1);
	putbits(1, 2); // BTYPE 01: fixed Huffman
	while (p < end && !overflow) {
		UWORD len = 0, dist = 0;
		if (p + 2 < end) {
			UWORD h = HASH(p), c = head[h];
			head[h] = p;
			if (c != NONE) {
				const UBYTE *a = win + c, *b = win + p;
				UWORD max = (UWORD)(end - p), l = 0;
				if (max > MAXMATCH)
					max = MAXMATCH;
				while (l < max && a[l] == b[l])
					l++;
				if (l >= 3) {
					len = l;
					dist = (UWORD)(p - c);
				}
			}
		}
		if (len) {
			UWORD q;
			put_match(len, dist);
			for (q = (UWORD)(p + 1); q < p + len && q + 2 < end; q++)
				head[HASH(q)] = q;
			p = (UWORD)(p + len);
		} else {
			putbits(lit_code[win[p]], lit_len[win[p]]);
			p++;
		}
	}
	putbits(lit_code[256], lit_len[256]); // end of block
	if (overflow || (ULONG)olen * 8 + (ULONG)bitcnt - (ULONG)start_cnt
			    > (ULONG)blen * 8 + 3 + 7 + 32) {
		// Stored: header bits, pad to a byte, LEN, ~LEN, the raw bytes.
		UBYTE hdr[4];
		bitbuf = start_buf;
		bitcnt = start_cnt;
		olen = 0;
		overflow = 0;
		putbits((ULONG)final, 1);
		putbits(0, 2);
		if (bitcnt)
			putbits(0, 8 - bitcnt);
		emit(obuf, olen);
		hdr[0] = (UBYTE)blen;
		hdr[1] = (UBYTE)(blen >> 8);
		hdr[2] = (UBYTE)~hdr[0];
		hdr[3] = (UBYTE)~hdr[1];
		emit(hdr, 4);
		emit(win + HIST, blen);
	} else {
		emit(obuf, olen); // whole bytes; the rest stays in bitbuf
	}
}

static void slide(void) {
	int i;
	memcpy(win, win + HIST, HIST);
	for (i = 0; i < HSIZE; i++) {
		UWORD h = head[i];
		head[i] = (h != NONE && h >= HIST) ? (UWORD)(h - HIST) : NONE;
	}
	blen = 0;
}

int fm_deflate_begin(fm_deflate_output out, void *ctx) {
	if (!win)
		return FM_ERR_NOMEM;
	if (busy)
		return FM_ERR_INUSE;
	out_fn = out;
	out_ctx = ctx;
	memset(head, 0xFF, HSIZE * sizeof(UWORD)); // all NONE
	blen = 0;
	bitbuf = 0;
	bitcnt = 0;
	err = 0;
	busy = 1;
	return 0;
}

int fm_deflate_write(const UBYTE *buf, ULONG len) {
	if (!busy)
		return FM_ERR_IO;
	while (len && !err) {
		ULONG k = BLK - blen;
		if (k > len)
			k = len;
		memcpy(win + HIST + blen, buf, k);
		blen = (UWORD)(blen + k);
		buf += k;
		len -= k;
		if (blen == BLK) {
			block(0);
			slide();
		}
	}
	return err;
}

int fm_deflate_end(void) {
	int r;
	if (!busy)
		return FM_ERR_IO;
	if (!err) {
		block(1);
		if (bitcnt) { // last partial byte
			olen = 0;
			putbits(0, 8 - bitcnt);
			emit(obuf, olen);
		}
	}
	r = err;
	busy = 0;
	return r;
}

void fm_deflate_abort(void) {
	busy = 0;
}
