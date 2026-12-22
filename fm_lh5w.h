// fm_lh5w - streaming LHA -lh5- encoder (the dominant LHA method; every
// LHA reader decodes it, and fm_lz5 does).
//
// LZ77 over an 8K window (4K history + 4K chunk, one hash candidate per
// 3-byte prefix, as fm_deflate), commands collected for one or more
// chunks, then written as one LZHUF block: per-block Huffman tables for
// the code (literal/length) and offset alphabets, lengths limited to 16
// bits the way LHa does it, canonical codes in the order fm_lz5's tree
// builder expects.
//
// Memory (~41K) is taken with fm_mem_alloc when a write session starts
// (fm_lh5w_init) and given back when it ends (fm_lh5w_release): only an
// LHA being created holds it. One entry is encoded at a time.
#pragma once

#include <exec/types.h>

typedef LONG (*fm_lh5w_output)(void *ctx, const UBYTE *buf, ULONG n);

int fm_lh5w_init(void);     // 0, or FM_ERR_NOMEM
void fm_lh5w_release(void);

int fm_lh5w_begin(fm_lh5w_output out, void *ctx);
int fm_lh5w_write(const UBYTE *buf, ULONG len);
int fm_lh5w_end(void);      // flush the last block and bits
void fm_lh5w_abort(void);
