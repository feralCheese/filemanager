// fm_lzs - the two LArc methods LHA readers also accept, ported from
// lhasa (MIT, Simon Howard):
//   -lzs- (lzs_decoder.c): LZSS, 2K history; each command is a flag bit,
//         then 8 literal bits or an 11-bit position + 4-bit length.
//   -lz5- (lz5_decoder.c): LZSS, 4K history pre-filled with a fixed
//         pattern; runs of 8 commands behind a flag byte. (LArc's "lz5" is
//         unrelated to LHA's -lh5-.)
// -lz4- is stored data, handled by fm_lha like -lh0-.
#pragma once

#include "fm_lz5.h" // fm_bits, fm_lz5_src

struct fm_lzs {
	struct fm_bits in;
	UWORD ringpos, mask;
	UWORD copypos, copyleft;
	UBYTE larc5;     // 1: -lz5-, 0: -lzs-
	UBYTE flags;     // -lz5-: command flags of the current run
	UBYTE nflags;    // -lz5-: commands left in the run
	UBYTE ring[4096];
};

void fm_lzs_begin(struct fm_lzs *s, fm_lz5_src src, void *ctx, int larc5);
// As fm_lz5_run.
int fm_lzs_run(struct fm_lzs *s, UBYTE *dst, ULONG want);
