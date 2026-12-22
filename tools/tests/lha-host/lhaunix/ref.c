/* Reference tool for -lh2-/-lh3- built from LHa for UNIX's own code
 * (dhuf.c is #included below so the -lh2- encoder can use its tree;
 * shuf.c, maketbl.c and maketree.c are compiled unchanged).
 *
 *   lhaunix_ref enc2 IN OUT.lzh          -lh2- archive of IN (one entry)
 *   lhaunix_ref enc3 IN OUT.lzh [SEED]   -lh3- archive of IN, random block
 *                                        sizes and offset-table modes
 *   lhaunix_ref dec ARCH OUT             decode the first entry with LHa's
 *                                        decoders (slide.c's loop)
 *
 * The encoders exist only to make test streams: LHa never wrote these
 * methods. -lh2- uses dhuf.c's encode_c_dyn and an offset encoder that
 * mirrors decode_p_dyn; -lh3- writes shuf.c's block format with
 * maketree.c's code lengths. Every stream is checked by decoding it with
 * LHa's decoders (check-lha-host.py), then compared with fm_lh2. */
#include <stdarg.h>
#include "lha.h"

unsigned short dicbit, maxmatch, bitbuf;
long decode_count;
unsigned int n_max;
unsigned short left[2 * NC - 1], right[2 * NC - 1];
unsigned char c_len[NC], pt_len[NPT];
unsigned short c_table[4096], pt_table[256], c_code[NC], pt_code[NPT];

void error(const char *fmt, ...) {
	va_list a;
	va_start(a, fmt);
	vfprintf(stderr, fmt, a);
	va_end(a);
	fputc('\n', stderr);
}

void fatal_error(const char *fmt, ...) {
	va_list a;
	va_start(a, fmt);
	vfprintf(stderr, fmt, a);
	va_end(a);
	fputc('\n', stderr);
	exit(3);
}

void init_code_cache(void) {}

/* ---- bit I/O on memory (bitio.c semantics; reads past the end give 0) */
static unsigned char *ib, *ob;
static long ilen, ipos, olen, ocap;
static unsigned char subbitbuf, bitcount;
static unsigned int obits, ocount; /* writer: pending bits */

void fillbuf(unsigned char n) {
	while (n > bitcount) {
		n -= bitcount;
		bitbuf = (unsigned short)((bitbuf << bitcount)
					  + (subbitbuf >> (8 - bitcount)));
		subbitbuf = ipos < ilen ? ib[ipos++] : 0;
		bitcount = 8;
	}
	bitcount -= n;
	bitbuf = (unsigned short)((bitbuf << n) + (subbitbuf >> (8 - n)));
	subbitbuf <<= n;
}

unsigned short getbits(unsigned char n) {
	unsigned short x = bitbuf >> (16 - n);
	fillbuf(n);
	return x;
}

void init_getbits(void) {
	bitbuf = 0;
	subbitbuf = 0;
	bitcount = 0;
	fillbuf(16);
}

static void out_byte(int c) {
	if (olen == ocap) {
		ocap = ocap ? ocap * 2 : 65536;
		ob = realloc(ob, ocap);
	}
	ob[olen++] = (unsigned char)c;
}

void putcode(unsigned char n, unsigned short x) { /* leftmost n bits */
	while (n--) {
		obits = (obits << 1) | ((x >> 15) & 1);
		x <<= 1;
		if (++ocount == 8) {
			out_byte(obits & 0xFF);
			obits = ocount = 0;
		}
	}
}

void putbits(unsigned char n, unsigned short x) { /* rightmost n bits */
	if (n)
		putcode(n, (unsigned short)(x << (16 - n)));
}

void init_putbits(void) { obits = ocount = 0; olen = 0; }

static void flush_bits(void) {
	while (ocount)
		putcode(1, 0);
}

/* ---- LHa's dynamic Huffman code, with its statics visible ---- */
#include "dhuf.c"

/* Offset encoder mirroring decode_p_dyn: the same band-growth rule, the
 * path read off from leaf to root as encode_c_dyn does. */
static void encode_p_dyn(unsigned int pos) {
	unsigned int bits = 0, q;
	int c = pos >> 6, cnt = 0;

	while ((unsigned long)decode_count > nextcount) {
		make_new_node(nextcount / 64);
		if ((nextcount += 64) >= (unsigned long)nn)
			nextcount = 0xffffffff;
	}
	q = s_node[c + N_CHAR];
	while (q != ROOT_P) {
		bits >>= 1;
		if (q & 1)
			bits |= 0x80000000UL;
		cnt++;
		q = parent[q];
	}
	if (cnt <= 16) {
		putcode(cnt, bits >> 16);
	} else {
		putcode(16, bits >> 16);
		putbits(cnt - 16, bits);
	}
	update_p(c);
	putbits(6, pos & 0x3f);
}

/* ---- greedy LZSS parse over an 8K window ---- */
struct cmd { unsigned short code, pos; };
static struct cmd *cmds;
static long ncmd;

static void parse(const unsigned char *d, long n) {
	static long head[1 << 15];
	long i = 0;
	memset(head, 0xFF, sizeof(head));
	cmds = malloc(sizeof(struct cmd) * (n + 1));
	ncmd = 0;
	while (i < n) {
		long len = 0, dist = 0;
		if (i + 2 < n) {
			unsigned h = ((d[i] << 10) ^ (d[i + 1] << 5) ^ d[i + 2])
				     & 0x7FFF;
			long c = head[h];
			head[h] = i;
			if (c >= 0 && i - c <= 8192) {
				long l = 0, max = n - i < 256 ? n - i : 256;
				while (l < max && d[c + l] == d[i + l])
					l++;
				if (l >= 3) {
					len = l;
					dist = i - c;
				}
			}
		}
		if (len) {
			long q;
			cmds[ncmd].code = (unsigned short)(len + 253);
			cmds[ncmd++].pos = (unsigned short)(dist - 1);
			for (q = i + 1; q < i + len && q + 2 < n; q++)
				head[((d[q] << 10) ^ (d[q + 1] << 5) ^ d[q + 2])
				     & 0x7FFF] = q;
			i += len;
		} else {
			cmds[ncmd++].code = d[i++];
		}
	}
}

static void enc2(const unsigned char *d, long n) {
	long k, done = 0;
	n_max = 286;
	maxmatch = MAXMATCH;
	dicbit = 13;
	init_putbits();
	start_c_dyn();
	start_p_dyn();
	for (k = 0; k < ncmd; k++) {
		decode_count = done;
		encode_c_dyn(cmds[k].code);
		if (cmds[k].code >= 256) {
			encode_p_dyn(cmds[k].pos);
			done += cmds[k].code - 253;
		} else {
			done++;
		}
	}
	flush_bits();
	(void)d;
	(void)n;
}

/* ---- -lh3- block writer (shuf.c's format) ---- */
static unsigned rnd = 12345;
static unsigned next_rand(void) {
	rnd = rnd * 1103515245u + 12345u;
	return (rnd >> 16) & 0x7FFF;
}

static void ready_made1(void) { /* shuf.c ready_made(1), np = 128 */
	static const int fixed1[] = {2, 0x01, 0x01, 0x03, 0x06, 0x0D, 0x1F,
				     0x4E, 0};
	const int *tbl = fixed1;
	int i, j = *tbl++;
	unsigned int code = 0, weight = 1u << (16 - j);
	for (i = 0; i < 128; i++) {
		while (*tbl == i) {
			j++;
			tbl++;
			weight >>= 1;
		}
		pt_len[i] = (unsigned char)j;
		pt_code[i] = (unsigned short)code;
		code += weight;
	}
}

static long stats[4];

static void enc3_block(long from, long to) {
	unsigned short cf[2 * N1], pf[2 * 128], ccode[N1];
	unsigned char clen[N1];
	int i, used_c = 0, used_p = 0, last_c = 0, last_p = 0, mode;
	long k;

	memset(cf, 0, sizeof(cf));
	memset(pf, 0, sizeof(pf));
	for (k = from; k < to; k++) {
		int c = cmds[k].code >= 285 ? 285 : cmds[k].code;
		cf[c]++;
		if (cmds[k].code >= 256)
			pf[cmds[k].pos >> 6]++;
	}
	for (i = 0; i < N1; i++)
		if (cf[i]) {
			used_c++;
			last_c = i;
		}
	for (i = 0; i < 128; i++)
		if (pf[i]) {
			used_p++;
			last_p = i;
		}
	putbits(16, (unsigned short)(to - from));
	if (used_c == 1) { /* three 1s, then the one code */
		for (i = 0; i < 3; i++) {
			putbits(1, 1);
			putbits(4, 0);
		}
		putbits(9, last_c);
		memset(clen, 0, sizeof(clen));
		stats[0]++;
	} else {
		make_tree(N1, cf, clen, ccode);
		for (i = 0; i < N1; i++) {
			if (clen[i]) {
				putbits(1, 1);
				putbits(4, clen[i] - 1);
			} else {
				putbits(1, 0);
			}
		}
	}
	/* offsets: sent, single, or the built-in table */
	mode = used_p == 0 ? 0 : used_p == 1 ? 2 : (next_rand() & 1);
	if (mode == 1) {
		make_tree(128, pf, pt_len, pt_code);
		for (i = 0; i < 128; i++)
			if (pt_len[i] > 15)
				mode = 0;
	}
	if (mode == 0) {
		putbits(1, 0);
		ready_made1();
		stats[1]++;
	} else if (mode == 2) {
		putbits(1, 1);
		for (i = 0; i < 3; i++)
			putbits(4, 1);
		putbits(7, last_p);
		memset(pt_len, 0, 128);
		stats[2]++;
	} else {
		putbits(1, 1);
		for (i = 0; i < 128; i++)
			putbits(4, pt_len[i]);
		stats[3]++;
	}
	for (k = from; k < to; k++) {
		int code = cmds[k].code, c = code >= 285 ? 285 : code;
		putcode(clen[c], ccode[c]); /* codes are left-aligned */
		if (c == 285)
			putbits(8, code - 285);
		if (code >= 256) {
			int j = cmds[k].pos >> 6;
			putcode(pt_len[j], pt_code[j]);
			putbits(6, cmds[k].pos & 0x3f);
		}
	}
}

static void enc3(void) {
	long k = 0;
	init_putbits();
	while (k < ncmd) {
		long size;
		unsigned r = next_rand() % 8;
		size = r == 0 ? 1 : r == 1 ? 2 + next_rand() % 50
				   : 500 + next_rand() % 30000;
		if (size > ncmd - k)
			size = ncmd - k;
		enc3_block(k, k + size);
		k += size;
	}
	flush_bits();
	fprintf(stderr, "lh3 blocks: single code %ld, built-in offsets %ld, "
		"single offset %ld, sent offsets %ld\n",
		stats[0], stats[1], stats[2], stats[3]);
}

/* ---- level-0 archive of one entry ---- */
static unsigned short crc16(const unsigned char *p, long n) {
	unsigned short c = 0;
	int i;
	while (n--) {
		c ^= *p++;
		for (i = 0; i < 8; i++)
			c = (c & 1) ? (c >> 1) ^ 0xA001 : c >> 1;
	}
	return c;
}

static void put32(unsigned char *p, unsigned long v) {
	p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24;
}

static void write_archive(const char *path, const char *method,
			  const unsigned char *d, long n) {
	unsigned char h[64];
	const char *name = "data.bin";
	int nl = (int)strlen(name), hs = 22 + nl, i, sum = 0;
	unsigned short crc = crc16(d, n);
	FILE *f = fopen(path, "wb");

	memset(h, 0, sizeof(h));
	h[0] = (unsigned char)hs;
	memcpy(h + 2, method, 5);
	put32(h + 7, olen);
	put32(h + 11, n);
	put32(h + 15, 0x5D966440UL); /* 2026-12-22 */
	h[19] = 0x20;
	h[20] = 0;
	h[21] = (unsigned char)nl;
	memcpy(h + 22, name, nl);
	h[22 + nl] = crc & 0xFF;
	h[23 + nl] = crc >> 8;
	for (i = 2; i < hs + 2; i++)
		sum += h[i];
	h[1] = (unsigned char)sum;
	fwrite(h, 1, hs + 2, f);
	fwrite(ob, 1, olen, f);
	fputc(0, f);
	fclose(f);
}

static unsigned char *load(const char *path, long *n) {
	FILE *f = fopen(path, "rb");
	unsigned char *d;
	if (!f)
		fatal_error("cannot open %s", path);
	fseek(f, 0, SEEK_END);
	*n = ftell(f);
	fseek(f, 0, SEEK_SET);
	d = malloc(*n + 1);
	if (fread(d, 1, *n, f) != (size_t)*n)
		fatal_error("short read");
	fclose(f);
	return d;
}

/* slide.c decode() for -lh2-/-lh3- */
static int dec(const char *arch, const char *outpath) {
	long n, orig, comp, hs, done = 0;
	unsigned char *a = load(arch, &n), dtext[8192];
	unsigned int loc = 0, i;
	int lh3;
	FILE *o;

	hs = a[0] + 2;
	lh3 = a[5] == '3';
	if (a[2] != '-' || a[3] != 'l' || a[4] != 'h' || (a[5] != '2' && !lh3))
		fatal_error("not an -lh2-/-lh3- entry");
	comp = a[7] | a[8] << 8 | a[9] << 16 | (long)a[10] << 24;
	orig = a[11] | a[12] << 8 | a[13] << 16 | (long)a[14] << 24;
	if (a[20] == 1) { /* level 1: skip the extended headers */
		long q = a[0];
		unsigned sz = a[q] | a[q + 1] << 8;
		while (sz) {
			comp -= sz;
			q += sz;
			sz = a[q] | a[q + 1] << 8;
		}
		hs = q + 2;
	} else if (a[20] == 2) {
		hs = a[0] | a[1] << 8;
	}
	ib = a + hs;
	ilen = comp;
	ipos = 0;
	dicbit = 13;
	memset(dtext, ' ', sizeof(dtext));
	if (lh3)
		decode_start_st0();
	else
		decode_start_dyn();
	o = fopen(outpath, "wb");
	decode_count = 0;
	while (decode_count < orig) {
		unsigned int c = lh3 ? decode_c_st0() : decode_c_dyn();
		if (c < 256) {
			dtext[loc++] = (unsigned char)c;
			loc &= 8191;
			fputc(c, o);
			decode_count++;
		} else {
			unsigned int len = c - 253;
			unsigned int off = (lh3 ? decode_p_st0() : decode_p_dyn()) + 1;
			unsigned int pos = (loc - off) & 8191;
			decode_count += len;
			for (i = 0; i < len; i++) {
				unsigned char b = dtext[(pos + i) & 8191];
				dtext[loc++] = b;
				loc &= 8191;
				fputc(b, o);
			}
		}
	}
	fclose(o);
	(void)done;
	return 0;
}

int main(int argc, char **argv) {
	long n;
	unsigned char *d;

	if (argc >= 4 && !strcmp(argv[1], "dec"))
		return dec(argv[2], argv[3]);
	if (argc < 4)
		return 2;
	d = load(argv[2], &n);
	parse(d, n);
	if (!strcmp(argv[1], "enc2")) {
		enc2(d, n);
		write_archive(argv[3], "-lh2-", d, n);
	} else if (!strcmp(argv[1], "enc3")) {
		if (argc >= 5)
			rnd = (unsigned)atol(argv[4]);
		enc3();
		write_archive(argv[3], "-lh3-", d, n);
	} else {
		return 2;
	}
	{
		long k, m = 0;
		for (k = 0; k < ncmd; k++)
			m += cmds[k].code >= 256;
		fprintf(stderr, "%ld bytes -> %ld packed, %ld commands, %ld "
			"matches\n", n, olen, ncmd, m);
	}
	return 0;
}
