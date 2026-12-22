// fm_inflate - streaming DEFLATE decoder (RFC 1951) for archive providers
// (task 6.2). Format-neutral: the caller supplies compressed bytes through
// a callback and pulls decompressed bytes in any amounts.
//
// Memory (design D5): one 32K history window, the Huffman tables and a
// 512-byte input buffer, carved once from FM_POOL_ARCHIVE. Hence one
// stream at a time: begin() refuses a second one with FM_ERR_INUSE.
// Decoding is canonical-Huffman bit by bit (zlib's puff approach): small
// tables, no table-building cost per block; speed is tuned in 7.3 if the
// measurements ask for it.
#pragma once

#include <exec/types.h>

// Fill buf with up to max compressed bytes. Returns the count, 0 at the end
// of the compressed data, <0 = FM_ERR_* (passed on by fm_inflate_read).
typedef LONG (*fm_inflate_input)(void *ctx, UBYTE *buf, ULONG max);

// Carve the window and tables from FM_POOL_ARCHIVE (call once at startup,
// after fm_pool_init). Returns 1 if inflating is available.
int fm_inflate_init(void);

// Start a stream. 0, FM_ERR_INUSE (another stream is open) or FM_ERR_NOMEM
// (no window: the archive pool could not be allocated).
int fm_inflate_begin(fm_inflate_input in, void *ctx);

// Up to len decompressed bytes into out: >0 count, 0 = end of the stream,
// <0 = FM_ERR_BADARCHIVE for invalid data (or the input's error).
LONG fm_inflate_read(UBYTE *out, ULONG len);

// Finish (or abandon) the stream; frees the window for the next one.
void fm_inflate_end(void);

// DEFLATE length/distance tables (RFC 1951 3.2.5), shared with fm_deflate:
// symbol 257+i codes lengths fm_dfl_lbase[i] + fm_dfl_lext[i] extra bits,
// distance symbol j codes fm_dfl_dbase[j] + fm_dfl_dext[j] extra bits.
extern const UWORD fm_dfl_lbase[29];
extern const UBYTE fm_dfl_lext[29];
extern const UWORD fm_dfl_dbase[30];
extern const UBYTE fm_dfl_dext[30];
