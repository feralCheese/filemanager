# Proposal: LHA -lh2- and -lh3- support

## Why

The `lha-provider` change refused the experimental LHA 2.x methods
`-lh2-` and `-lh3-` because no reference decoder had been found, leaving
an open question in its design. LHa for UNIX (jca02266/lha, the
autoconf continuation of LHa for UNIX 1.14i by Tsugio Okamoto and Nobutaka
Watazaki, based on Haruyasu Yoshizaki's LHarc/LHA code) contains both
decoders: `-lh2-` in `dhuf.c` (dynamic Huffman) and `-lh3-` in `shuf.c`
(static Huffman), dispatched from `slide.c`. With a reference available,
the provider can read every LHA method instead of refusing these two.

## What Changes

- The LHA provider decodes `-lh2-` (LZSS over an 8K history, adaptive
  Huffman codes for literals/lengths and for offsets, the offset tree
  growing with the output) and `-lh3-` (LZSS over 8K, static Huffman
  blocks with a transmitted or built-in offset table), with the same
  CRC-16 and size checks as every other method.
- The format-coverage requirement no longer refuses `-lh2-`/`-lh3-`; the
  remaining refusals are other archivers' methods (PMarc, LHark).
- Test fixtures: the two real-world archives in lhasa's corpus
  (`unlha32/lh2.lzh`, `unlha32/lh3.lzh`), checked against their header
  CRC-16 and against LHa for UNIX itself; paths the small fixtures cannot
  reach (adaptive tree rebuilds after 32K symbols, multi-block static
  streams) are exercised by streams made with LHa for UNIX's own code.

## Capabilities

### Modified Capabilities

- `filemanager-providers`: "LHA format coverage on read" - `-lh2-` and
  `-lh3-` move from refused to supported.

## Impact

- New source `fm_lh2.c/h` (both methods; ~11.5K state + 8K history per
  open entry, allocated per entry like the other decoders).
- `fm_lha.c`: method table entries; `fm_lz5.c`: its canonical tree
  builder shared.
- Tests: check-lha-host.py, LhaTest on the floppies, emulator Test runs.
