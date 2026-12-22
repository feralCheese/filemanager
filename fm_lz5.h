// fm_lz5 - LHA "LZHUF" decoder: -lh4-/-lh5-/-lh6-/-lh7-/-lhx-, plus the
// MSB-first bit reader the other LHA decoders (fm_lh1, fm_lzs) share.
//
// Ported from lhasa's lib/lh_new_decoder.c + bit_stream_reader.c +
// tree_decode.c (MIT, Simon Howard), cross-checked against libarchive's
// "LZHUF" state machine. The methods differ only in the history size and
// the width of the offset-table count field:
//
//   method  ring (bytes)  offbits  max distance
//   -lh4-   8K            4        8K   (writers use 4K; same stream format)
//   -lh5-   8K            4        8K
//   -lh6-   32K           5        32K
//   -lh7-   64K           5        64K
//   -lhx-   512K          5        512K
//
// The ring is exactly the largest distance the format can express
// (offset code p covers distances up to 2^p, p <= ringbits); an offset
// code beyond it is corrupt data. lhasa provisions twice that, which
// changes nothing for valid streams. See design D3 in change lha-provider.
//
// Decoding is incremental and resumable: compressed bytes are pulled from
// the source callback on demand (so they can arrive through the 512-byte
// provider window), a match that does not fit the caller's buffer resumes
// on the next call, and a negative source return (e.g. FM_ERR_CANCEL)
// propagates out of any call and stays sticky.
#pragma once

#include <exec/types.h>

// Source of compressed bytes. Fills dst with up to want bytes; returns the
// count read (may be partial), 0 at the end of the stream, or a negative
// fm_provider error code.
typedef int (*fm_lz5_src)(void *ctx, UBYTE *dst, ULONG want);

// MSB-first bit reader over a source.
struct fm_bits {
	fm_lz5_src src;
	void *ctx;
	ULONG cache; // valid bits at the top
	int nbits;   // how many (0..32)
	int err;     // sticky: 0 or negative FM_ERR_*
};

void fm_bits_init(struct fm_bits *b, fm_lz5_src src, void *ctx);
// Make at least n (1..25) bits available. 0, or -1 on error/end of data.
int fm_bits_fill(struct fm_bits *b, int n);
// Consume and return the next n bits (1..16); -1 on error.
int fm_bits_get(struct fm_bits *b, int n);
// The next n bits (1..16) without consuming them; -1 on error.
int fm_bits_peek(struct fm_bits *b, int n);

// Canonical Huffman decode trees (shared with fm_lh2's -lh3-): t holds
// tree_len UWORDs (2 per symbol); lengths[0..n) are code lengths, 0 =
// unused, at most 16. fm_tree_build returns 0 if the lengths do not form
// a tree that fits. fm_tree_read walks one code, returning the symbol or
// -1 when the bits run out (b->err says why).
int fm_tree_build(UWORD *t, unsigned int tree_len, const UBYTE *lengths,
		  int n);
int fm_tree_read(struct fm_bits *b, const UWORD *t);

// One decode stream. The ring is supplied by the caller (fm_lha allocates
// it with the stream when an entry is opened).
struct fm_lz5 {
	struct fm_bits in;
	UBYTE *ring;      // history, ringmask + 1 bytes
	ULONG ringmask;
	ULONG ringpos;    // next write position
	ULONG copypos;    // pending match: next source position ...
	UWORD copyleft;   // ... and bytes still to copy
	UWORD cmdleft;    // commands left in the current block
	UBYTE ringbits;   // log2 of the ring size
	UBYTE offbits;    // width of the offset-table count: 4 or 5
	UBYTE started;    // a block has been read
	// Block tables as binary decode trees (leaf bit 0x8000, lhasa shape).
	UWORD code[510 * 2]; // literal/match-length tree (510 symbols)
	UWORD temp[31 * 2];  // tree describing the code table
	UWORD off[31 * 2];   // offset tree
	UBYTE lengths[510];  // code-length scratch for tree building
};

// Reset s for a new entry. ring holds 1 << ringbits bytes; it is filled
// with spaces (both reference decoders do, so a stream may refer back
// before its first byte).
void fm_lz5_begin(struct fm_lz5 *s, fm_lz5_src src, void *ctx, UBYTE *ring,
		  int ringbits, int offbits);

// Decode up to want bytes into dst. Returns the count written (less than
// want only when the stream ends), or a negative FM_ERR_*, sticky. The
// caller stops at the entry's original size.
int fm_lz5_run(struct fm_lz5 *s, UBYTE *dst, ULONG want);
