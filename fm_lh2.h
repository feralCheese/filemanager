// fm_lh2 - decoders for LHA's experimental 2.x methods, both LZSS over an
// 8K history (change lha-lh2-lh3):
//   -lh2-  adaptive Huffman codes for literals/lengths (286 codes, the last
//          one followed by 8 extra length bits) and for offsets (a tree of
//          64-byte offset bands that gains a band each time 64 more bytes
//          have been output), offset low 6 bits sent plain;
//   -lh3-  static Huffman blocks: a 16-bit command count, a 286-entry code
//          length table (flag bit + 4 bits), then either a 128-entry offset
//          length table (4 bits each) or a built-in one.
// Ported from LHa for UNIX (jca02266/lha): src/dhuf.c (decode_start_dyn,
// decode_c_dyn, decode_p_dyn and the tree update they share with -lh1-),
// src/shuf.c (decode_start_st0, decode_c_st0, decode_p_st0, read_tree_c,
// read_tree_p, ready_made) and the decode loop in src/slide.c. The
// adaptive tree code is a literal port: its update order decides every
// later code, so it must not be "improved".
#pragma once

#include "fm_lz5.h" // fm_bits, fm_lz5_src, fm_tree_*

#define FM_LH2_TREE 884 // dhuf.c TREESIZE: 2 * 314 code nodes + 256 offset

struct fm_lh2 {
	struct fm_bits in;
	ULONG count;              // bytes output so far (decode_count)
	UWORD ringpos;
	UWORD copypos, copyleft;  // pending match
	UBYTE lh3;
	union {
		struct { // -lh2- (dhuf.c)
			WORD child[FM_LH2_TREE], parent[FM_LH2_TREE];
			WORD block[FM_LH2_TREE], edge[FM_LH2_TREE];
			WORD stock[FM_LH2_TREE], s_node[FM_LH2_TREE / 2];
			UWORD freq[FM_LH2_TREE];
			UWORD total_p;
			WORD avail, n1, most_p;
			ULONG nn, nextcount;
		} d;
		struct { // -lh3- (shuf.c)
			UWORD blocksize;
			UWORD ctree[286 * 2], ptree[128 * 2];
			UBYTE c_len[286], pt_len[128];
		} s;
	} u;
	UBYTE ring[8192];
};

// lh3: 0 for -lh2-, 1 for -lh3-.
void fm_lh2_begin(struct fm_lh2 *s, fm_lz5_src src, void *ctx, int lh3);
// As fm_lz5_run.
int fm_lh2_run(struct fm_lh2 *s, UBYTE *dst, ULONG want);
