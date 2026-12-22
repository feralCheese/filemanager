# Design: LHA -lh2- and -lh3-

## Context

`lha-provider` refused `-lh2-`/`-lh3-` (its design D8) because lhasa,
libarchive, delharc, jslha and 7-Zip have no decoder for them. LHa for UNIX
does: `src/slide.c` dispatches lh2 to `decode_c_dyn`/`decode_p_dyn`/
`decode_start_dyn` (`dhuf.c`) and lh3 to `decode_c_st0`/`decode_p_st0`/
`decode_start_st0` (`shuf.c`), with an 8K history (`LZHUFF2_DICBIT` =
`LZHUFF3_DICBIT` = 13). Both are LZSS: code < 256 is a literal, otherwise
a match of length code - 253 at distance `decode_p() + 1`.

Real fixtures: only lhasa's `unlha32/lh2.lzh` and `unlha32/lh3.lzh` (2853
bytes each, MIT licence text, level-2 headers with the data CRC-16).

## Decisions

### D1: A literal port in one module, fm_lh2
`fm_lh2.c/h` holds both methods (they share the bit reader, history and
decode loop; their tables are a union). The -lh2- adaptive tree is ported
line for line from `dhuf.c` - node table with blocks of equal frequency,
leader swaps, rebuild at 0x8000, and the offset tree that gains a 64-byte
band whenever the output passes the next multiple of 64 (`decode_count >
nextcount`, counted before the match is copied) - because every later
code depends on the exact update order. -lh3- follows `shuf.c`: per block a
16-bit command count, 286 code lengths (flag bit + 4 bits + 1; three 1s
first = a single code of 9 bits, taking no bits per command), then either
128 offset lengths of 4 bits (three 1s = single band of 7 bits) or the
built-in "8K buf" table (`ready_made(1)`); codes 285 carry 8 extra length
bits. Its Huffman tables use fm_lz5's canonical tree builder (now
`fm_tree_build`/`fm_tree_read`), which matches LHa's `make_table` for the
complete codes LHa accepts.

Memory per open entry: 11.5K tables + 8K history (fm_mem_alloc, like the
other decoders).

### D2: Verification against LHa for UNIX itself
- The two real archives: their header CRC-16 (checked by the provider) and
  byte-identical output from LHa for UNIX's decoders.
- `tools/tests/lha-host/lhaunix/`: `dhuf.c`, `shuf.c`, `maketbl.c` and
  `maketree.c` compiled unchanged with a shim header (`lhaunix_ref.exe`).
  As LHa never wrote these methods, the tool also makes test streams: -lh2-
  with dhuf.c's own `encode_c_dyn` and an offset encoder mirroring
  `decode_p_dyn`; -lh3- with shuf.c's block format and `make_tree` code
  lengths, random block sizes and every offset-table form. Every stream
  must decode to its input with LHa's decoders and with fm_lha - large
  enough to reach the adaptive trees' rebuilds (12 code-tree and 5
  offset-tree rebuilds in the largest), all 128 offset bands and many
  blocks. Random byte damage must give a clean "damaged archive".

## Risks / Trade-offs

- [Only two real archives exist] -> the generated streams exercise every
  path through LHa's own decoder code, so fm_lh2 is checked against the
  reference implementation, not against a re-derivation.
- [Licence] fm_lh2 is a port of LHa for UNIX's algorithm (credited in the
  source); no LHa for UNIX file is linked into the program - the copies are
  used only by the host test tool.

## Open Questions

None.
