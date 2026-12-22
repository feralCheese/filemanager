// fm_crc - CRC-32 (IEEE 802.3, as used by ZIP), table-light for 512K:
// a 16-entry nibble table (64 bytes) instead of the usual 1K byte table.
#pragma once

#include <exec/types.h>

// Running CRC: start with crc = 0, feed the data in pieces, the result of
// the last call is the CRC of everything fed.
ULONG fm_crc32(ULONG crc, const UBYTE *p, ULONG n);

// CRC-16/ARC (polynomial 0xA001 reflected, start 0), as used by LHA for
// entry data and level-2 headers. Running, like fm_crc32 (no inversion).
UWORD fm_crc16(UWORD crc, const UBYTE *p, ULONG n);
