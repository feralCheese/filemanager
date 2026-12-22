// fm_lh1 - LHA -lh1- decoder: LZSS over a 4K history with an adaptive
// (dynamic) Huffman code for literals/lengths and a fixed code for the
// offset's top 6 bits. Not RLE, despite older notes: see lhasa's
// lib/lh1_decoder.c (MIT, Simon Howard), which this ports; the tree-update
// order must match it exactly or decoding drifts.
#pragma once

#include "fm_lz5.h" // fm_bits, fm_lz5_src

#define FM_LH1_CODES 314
#define FM_LH1_NODES (FM_LH1_CODES * 2 - 1)

struct fm_lh1_node {
	UWORD child;  // bit 15: leaf; low bits: code (leaf) or child index
	UWORD parent;
	UWORD freq;
	UWORD group;
};

struct fm_lh1 {
	struct fm_bits in;
	struct fm_lh1_node nodes[FM_LH1_NODES];
	UWORD leaf_nodes[FM_LH1_CODES];
	UWORD groups[FM_LH1_NODES];
	UWORD group_leader[FM_LH1_NODES];
	UWORD num_groups;
	UWORD ringpos;
	UWORD copypos, copyleft; // pending match
	UBYTE offset_lookup[256];
	UBYTE offset_lengths[64];
	UBYTE ring[4096];
};

void fm_lh1_begin(struct fm_lh1 *s, fm_lz5_src src, void *ctx);
// As fm_lz5_run.
int fm_lh1_run(struct fm_lh1 *s, UBYTE *dst, ULONG want);
