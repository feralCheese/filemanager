// fm_zip - ZIP archive provider (design D3, tasks 6.x).
//
// An archive is browsed as a directory-like location: "DF0:Games.zip/" is
// its root and "DF0:Games.zip/data/level1.bin" an entry inside it, while
// "DF0:Games.zip" stays the plain file in its drawer (owned by whichever
// provider holds the drawer). The archive file is read through that
// provider's open/seek/read, so ZIP code never touches AmigaDOS directly.
//
// Listing (6.1) walks the central directory one record per readdir() through
// a 512-byte window; nothing is cached. Directories that exist only as path
// prefixes ("a/b/c.txt" with no "a/" record) are shown once, using a small
// per-listing table of name hashes. Entries are read stored or deflated
// (fm_inflate; one deflated entry open at a time) and checked against their
// CRC-32 and size when the last byte has been read.
//
// Writing (6.3) creates NEW archives only: copying into "X.zip/..." while
// X.zip does not exist starts a write session (one at a time), entries are
// deflated with fm_deflate, and the provider's flush() writes the central
// directory. Existing archives are never modified (FM_ERR_NOTSUP).
#pragma once

#include "fm_provider.h"

// Listings open at once (pane, tree, nested find levels). Each holds one
// open handle on the archive file.
#define FM_ZIP_MAX_DIRS 3
// Entries open for reading at once.
#define FM_ZIP_MAX_FILES 2

extern const struct fm_provider_ops fm_zip_ops;
