// fm_str - small text helpers shared by every module (one copy each).
//
// Text builder: most of the UI's text is assembled piece by piece into
// one buffer. fm_bat() names the buffer; fm_bs()/fm_bn() then append with
// a single argument each, which keeps the many call sites small (an
// explicit buffer/position/size per call cost ~26 bytes a call). Text is
// always NUL-terminated and cut at max-1 characters. There is one current
// buffer: finish a piece of text before starting another (fm_bsave/
// fm_brestore let a helper borrow the builder).
#pragma once

#include <exec/types.h>
#include <graphics/rastport.h>

void fm_bat(char *buf, int max);  // start: buf = ""
int fm_bs(const char *s);         // append text; returns the length
int fm_bn(LONG v);                // append a decimal number
int fm_blen(void);                // the current length

struct fm_bstate {
	char *b;
	int n, max;
};
void fm_bsave(struct fm_bstate *s);
void fm_brestore(const struct fm_bstate *s);
void fm_bat_n(char *buf, int n, int max); // continue buf at n

// Explicit forms (any buffer, the builder untouched): append s or v at
// b[n]; NUL-terminated, at most max-1 characters. Return the length.
int fm_append(char *b, int n, int max, const char *s);
int fm_append_num(char *b, int n, int max, LONG v);

// AmigaDOS names are case-insensitive.
int fm_lower(int c);
int fm_name_cmp(const char *a, const char *b);

// s at (x, y) in rp, padded/clipped to cols characters (at most 99),
// JAM2 in fg on bg: overwrites whatever was there.
void fm_text(struct RastPort *rp, WORD x, WORD y, const char *s, int cols,
	     UBYTE fg, UBYTE bg);

// n / d with the 68000's own divs.w (C's / on ints calls a 32-bit library
// routine: bigger at every call site and much slower). For screen
// geometry - pixels by font width, row height, cell size: the quotient
// must fit in 16 bits and d must not be 0 (a divide-by-zero trap).
static inline WORD fm_divw(LONG n, WORD d) {
	LONG q = n;
	__asm__("divs.w %1,%0" : "+d"(q) : "dmi"(d) : "cc");
	return (WORD)q;
}
