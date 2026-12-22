// fm_lha - LHA archive provider (change lha-provider, design D1/D2).
//
// LHA and LZH are the same format under two extensions (LZH is the PC-era
// name for the same .lha bytes), so one provider claims both for browsing
// and extraction; only ".lha" is the create-time extension (archive_ext).
//
// An archive is browsed as a directory-like location: "DF0:Games.lha/" is
// its root and "DF0:Games.lha/data/level1.bin" an entry inside it. The
// archive file is read through its owning provider's open/seek/read, so
// LHA code never touches AmigaDOS directly (same rule as fm_zip).
//
// Read coverage: header levels 0-3 and every LHA method: -lh0- (stored),
// -lh1- (LZSS + adaptive Huffman, fm_lh1), the experimental 2.x -lh2-
// (adaptive) and -lh3- (static Huffman) (fm_lh2), -lh4-/-lh5-/-lh6-/-lh7-/
// -lhx- (LZHUF, fm_lz5), and LArc's -lzs-/-lz5- (fm_lzs) and -lz4-
// (stored). Entries of other archivers' methods (PMarc's -pm?-, LHark's
// -lk7-) and multi-volume entries are listed but refuse to open
// (FM_ERR_NOTSUP).
// Every entry's data is checked against its CRC-16 and size.
//
// Writing creates NEW archives with -lh5- (empty files -lh0-, drawers
// -lhd-); existing archives are never modified (FM_ERR_NOTSUP), mirroring
// fm_zip's write rules. Decoder and encoder memory is allocated per opened
// entry / write session (fm_mem_alloc), not from the pools.
#pragma once

#include "fm_provider.h"

// Listings open at once (pane, tree, find, and one per level while a tree
// is copied out: as deep as AmigaDOS's FM_ADOS_MAX_DIRS). All listings and
// entries of one archive share a single handle on the archive file.
#define FM_LHA_MAX_DIRS 6
// Entries open for reading at once.
#define FM_LHA_MAX_FILES 2

extern const struct fm_provider_ops fm_lha_ops;

// 1 since task 5.1: claims() routes .lha/.lzh paths to this provider (it
// was 0 while every operation was a stub, task 1.1).
#define FM_LHA_READY 1
