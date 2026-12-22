// fm_lzs - LArc -lzs- and -lz5- decoders. See fm_lzs.h.
#include "fm_lzs.h"
#include "fm_provider.h"

static void fill_lz5(UBYTE *p) {
	int i, j;

	for (i = 0; i < 256; i++) // a run of 13 of every byte value
		for (j = 0; j < 13; j++)
			*p++ = (UBYTE)i;
	for (i = 0; i < 256; i++)
		*p++ = (UBYTE)i;
	for (i = 0; i < 256; i++)
		*p++ = (UBYTE)(255 - i);
	for (i = 0; i < 128; i++)
		*p++ = 0;
	for (i = 0; i < 110; i++)
		*p++ = ' ';
	for (i = 0; i < 18; i++)
		*p++ = 0;
}

void fm_lzs_begin(struct fm_lzs *s, fm_lz5_src src, void *ctx, int larc5) {
	int i;

	fm_bits_init(&s->in, src, ctx);
	s->larc5 = (UBYTE)larc5;
	s->copyleft = 0;
	s->nflags = 0;
	if (larc5) {
		fill_lz5(s->ring);
		s->mask = 4095;
		s->ringpos = 4096 - 18;
	} else {
		for (i = 0; i < 2048; i++)
			s->ring[i] = ' ';
		s->mask = 2047;
		s->ringpos = 2048 - 17;
	}
}

// Next command: 1 = literal in *lit, 0 = match set up, <0 error,
// 2 = clean end of data.
static int command(struct fm_lzs *s, UBYTE *lit) {
	struct fm_bits *b = &s->in;
	int pos, len;

	if (!s->larc5) {
		int bit = fm_bits_get(b, 1);

		if (bit < 0)
			return b->err == FM_ERR_BADARCHIVE ? 2 : b->err;
		if (bit) {
			int c = fm_bits_get(b, 8);
			if (c < 0)
				return b->err;
			*lit = (UBYTE)c;
			return 1;
		}
		pos = fm_bits_get(b, 11);
		len = fm_bits_get(b, 4);
		if (pos < 0 || len < 0)
			return b->err;
		s->copypos = (UWORD)pos;
		s->copyleft = (UWORD)(len + 2);
		return 0;
	}
	// -lz5-: byte-aligned; the bit reader only ever holds whole bytes.
	if (!s->nflags) {
		int f = fm_bits_get(b, 8);

		if (f < 0)
			return b->err == FM_ERR_BADARCHIVE ? 2 : b->err;
		s->flags = (UBYTE)f;
		s->nflags = 8;
	}
	s->nflags--;
	if (s->flags & 1) {
		int c;

		s->flags >>= 1;
		c = fm_bits_get(b, 8);
		if (c < 0)
			return b->err == FM_ERR_BADARCHIVE ? 2 : b->err;
		*lit = (UBYTE)c;
		return 1;
	}
	s->flags >>= 1;
	pos = fm_bits_get(b, 8);
	len = fm_bits_get(b, 8);
	if (pos < 0 || len < 0)
		return b->err == FM_ERR_BADARCHIVE ? 2 : b->err;
	s->copypos = (UWORD)(((len & 0xF0) << 4) | pos);
	s->copyleft = (UWORD)((len & 0x0F) + 3);
	return 0;
}

int fm_lzs_run(struct fm_lzs *s, UBYTE *dst, ULONG want) {
	ULONG n = 0;

	while (n < want) {
		UBYTE c = 0;
		int r;

		if (s->copyleft) {
			UWORD pos = s->copypos;

			while (s->copyleft && n < want) {
				c = s->ring[pos];
				pos = (UWORD)((pos + 1) & s->mask);
				dst[n++] = c;
				s->ring[s->ringpos] = c;
				s->ringpos = (UWORD)((s->ringpos + 1) & s->mask);
				s->copyleft--;
			}
			s->copypos = pos;
			continue;
		}
		if (s->in.err < 0)
			return n > 0 && s->in.err == FM_ERR_BADARCHIVE
			       ? (int)n : s->in.err;
		r = command(s, &c);
		if (r == 2)
			return n > 0 ? (int)n : FM_ERR_BADARCHIVE;
		if (r < 0)
			return r;
		if (r == 1) {
			dst[n++] = c;
			s->ring[s->ringpos] = c;
			s->ringpos = (UWORD)((s->ringpos + 1) & s->mask);
		}
	}
	return (int)n;
}
