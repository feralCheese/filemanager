// fm_str - shared text helpers. See fm_str.h.
#include "support/gcc8_c_support.h"
#include "fm_str.h"

#include <intuition/intuition.h>
#include <proto/intuition.h>

static char *bb; // the builder's buffer, length, size
static int bn, bmax;

void fm_bat_n(char *buf, int n, int max) {
	bb = buf;
	bn = n;
	bmax = max;
	if (n < max)
		buf[n] = 0;
}

void fm_bat(char *buf, int max) {
	fm_bat_n(buf, 0, max);
}

int fm_append(char *b, int n, int max, const char *s) {
	while (*s && n < max - 1)
		b[n++] = *s++;
	b[n] = 0;
	return n;
}

int fm_bs(const char *s) {
	return bn = fm_append(bb, bn, bmax, s);
}

// v in decimal, into t (12 bytes); returns where the digits start.
static char *decimal(LONG v, char *t) {
	ULONG u = (ULONG)(v < 0 ? -v : v);
	char *p = t + 11;
	*p = 0;
	do {
		*--p = (char)('0' + u % 10);
		u /= 10;
	} while (u);
	if (v < 0)
		*--p = '-';
	return p;
}

int fm_append_num(char *b, int n, int max, LONG v) {
	char t[12];
	return fm_append(b, n, max, decimal(v, t));
}

int fm_bn(LONG v) {
	char t[12];
	return fm_bs(decimal(v, t));
}

int fm_blen(void) {
	return bn;
}

void fm_bsave(struct fm_bstate *s) {
	s->b = bb;
	s->n = bn;
	s->max = bmax;
}

void fm_brestore(const struct fm_bstate *s) {
	bb = s->b;
	bn = s->n;
	bmax = s->max;
}

int fm_lower(int c) {
	return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

int fm_name_cmp(const char *a, const char *b) {
	while (*a && fm_lower(*a) == fm_lower(*b)) {
		a++;
		b++;
	}
	return fm_lower((UBYTE)*a) - fm_lower((UBYTE)*b);
}

void fm_text(struct RastPort *rp, WORD x, WORD y, const char *s, int cols,
	     UBYTE fg, UBYTE bg) {
	static char line[100];
	struct IntuiText t;
	int n = 0;

	if (cols > (int)sizeof(line) - 1)
		cols = sizeof(line) - 1;
	if (cols <= 0)
		return;
	while (s[n] && n < cols) {
		line[n] = s[n];
		n++;
	}
	while (n < cols)
		line[n++] = ' ';
	line[n] = 0;
	t.FrontPen = fg;
	t.BackPen = bg;
	t.DrawMode = JAM2;
	t.LeftEdge = 0;
	t.TopEdge = 0;
	t.ITextFont = 0;
	t.IText = (UBYTE *)line;
	t.NextText = 0;
	PrintIText(rp, &t, x, y);
}
