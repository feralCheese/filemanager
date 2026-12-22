// fm_size - human-readable sizes. See fm_size.h.
#include "fm_size.h"
#include "fm_str.h"

// v in units of 1024^unit (unit >= 0), shown in the largest unit it fills,
// rounded to the nearest tenth below 10 and to a whole number above
// (like ls -h).
static int scaled(ULONG v, int unit) {
	static const char suffix[] = "BKMGT";
	ULONG whole = v, rem = 0, tenths;
	int shift = 0;

	while (whole >= 1024 && unit < 4) { // the unit whole is below 1024 of
		rem = v & ((1UL << (shift + 10)) - 1);
		shift += 10;
		whole = v >> shift;
		unit++;
	}
	// rem is the part below one new unit, in 2^shift steps; take its top
	// ten bits so the arithmetic stays in 32 bits.
	if (shift)
		rem >>= shift - 10; // 0..1023: thousandths-ish of the unit
	if (whole < 10) {
		tenths = (rem * 10 + 512) >> 10;
		if (tenths == 10) {
			whole++;
			tenths = 0;
		}
	} else {
		tenths = 0;
		if (rem >= 512)
			whole++;
	}
	if (whole >= 1024 && unit < 4) { // rounding reached the next unit
		whole = 1;
		tenths = 0;
		unit++;
	}
	fm_bn((LONG)whole);
	if (whole < 10 && shift) {
		char d[3] = { '.', (char)('0' + tenths), 0 };
		fm_bs(d);
	}
	{
		char s[2] = { suffix[unit], 0 };
		return fm_bs(s);
	}
}

int fm_bsize(ULONG v, int bytes_word) {
	if (v < 1024) {
		fm_bn((LONG)v);
		return bytes_word ? fm_bs(v == 1 ? " byte" : " bytes") : fm_blen();
	}
	return scaled(v, 0);
}

int fm_bkb(ULONG kb) {
	return scaled(kb, 1);
}

// The explicit forms borrow the builder and give it back.
int fm_size_bytes(char *b, int n, int max, ULONG v, int bytes_word) {
	struct fm_bstate st;
	fm_bsave(&st);
	fm_bat_n(b, n, max);
	n = fm_bsize(v, bytes_word);
	fm_brestore(&st);
	return n;
}

int fm_size_kb(char *b, int n, int max, ULONG kb) {
	struct fm_bstate st;
	fm_bsave(&st);
	fm_bat_n(b, n, max);
	n = fm_bkb(kb);
	fm_brestore(&st);
	return n;
}
