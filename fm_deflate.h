// fm_deflate - memory-lean streaming DEFLATE compressor (RFC 1951) for
// archive creation (task 6.3). Format-neutral: compressed bytes go to an
// output callback.
//
// Design ("start simple, measure later"): input is compressed in 4K blocks
// with LZ77 matches found through a hash table of 3-byte prefixes (one
// candidate per hash, no chains) over an 8K window (4K history + the
// current block), and coded with the fixed Huffman codes, so no code
// tables are built or sent. A block that would not shrink is written as a
// stored block instead, so incompressible data grows by only 5 bytes per 4K.
//
// Memory (design D5): window 8K + hash heads 4K + block output 4K, carved
// once from FM_POOL_ARCHIVE. One stream at a time (FM_ERR_INUSE).
#pragma once

#include <exec/types.h>

// Write n compressed bytes. Returns n, or <0 = FM_ERR_* (stops the stream).
typedef LONG (*fm_deflate_output)(void *ctx, const UBYTE *buf, ULONG n);

// Carve the buffers from FM_POOL_ARCHIVE (once, after fm_pool_init).
// Returns 1 if compressing is available.
int fm_deflate_init(void);

// Start a stream: 0, FM_ERR_INUSE or FM_ERR_NOMEM (no buffers).
int fm_deflate_begin(fm_deflate_output out, void *ctx);

// Compress len bytes. 0 or the output's FM_ERR_*.
int fm_deflate_write(const UBYTE *buf, ULONG len);

// Compress what is left, write the final block and release the stream.
// 0 or FM_ERR_*.
int fm_deflate_end(void);

// Drop the stream without finishing it (after an error or cancel).
void fm_deflate_abort(void);
