// fm_crc - CRC-32 with a nibble table. See fm_crc.h.
#include "fm_crc.h"

static const ULONG tab[16] = {
	0x00000000UL, 0x1db71064UL, 0x3b6e20c8UL, 0x26d930acUL,
	0x76dc4190UL, 0x6b6b51f4UL, 0x4db26158UL, 0x5005713cUL,
	0xedb88320UL, 0xf00f9344UL, 0xd6d6a3e8UL, 0xcb61b38cUL,
	0x9b64c2b0UL, 0x86d3d2d4UL, 0xa00ae278UL, 0xbdbdf21cUL,
};

ULONG fm_crc32(ULONG crc, const UBYTE *p, ULONG n) {
	crc = ~crc;
	while (n--) {
		crc ^= *p++;
		crc = (crc >> 4) ^ tab[crc & 15];
		crc = (crc >> 4) ^ tab[crc & 15];
	}
	return ~crc;
}

// CRC-16/ARC (reflected polynomial 0xA001), nibble table.
static const UWORD tab16[16] = {
	0x0000, 0xCC01, 0xD801, 0x1400, 0xF001, 0x3C00, 0x2800, 0xE401,
	0xA001, 0x6C00, 0x7800, 0xB401, 0x5000, 0x9C01, 0x8801, 0x4400,
};

UWORD fm_crc16(UWORD crc, const UBYTE *p, ULONG n) {
	while (n--) {
		crc ^= *p++;
		crc = (UWORD)((crc >> 4) ^ tab16[crc & 15]);
		crc = (UWORD)((crc >> 4) ^ tab16[crc & 15]);
	}
	return crc;
}
