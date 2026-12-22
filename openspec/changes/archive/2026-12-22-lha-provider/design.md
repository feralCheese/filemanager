# Design: LHA provider

## Context

See proposal.md for motivation. Current state that shapes the approach:

- `fm_zip` (fm_zip.c, ~1250 lines) is the reference archive provider: a
  512-byte read window per open handle via `struct zsrc`, streamed central
  directory walk, one deflated entry open at a time, write sessions that
  create NEW archives only, `claims()`/`error()` routing.
- The provider interface (fm_provider.h) is provider-neutral by contract;
  `FM_MAX_PROVIDERS` is 4, and 3 are used (amigados, zip, lha).
- fm_ops copies a tree by holding one open listing per directory level
  while it recurses; stack and fixed tables stay small (fm_zip keeps its
  scratch structs in .bss); 512K machines (Kickstart 1.3) are the
  baseline target.
- `cmd_pack` in fm_ui.c asked `fm_provider_archive_ext()` for the FIRST
  archive provider's extension; the menu item was a single entry.
- Tests live in `tools/tests` (check-extract.py, check-pack.py,
  make-test-zips.py) with emulation smoke tests (t7x ps1 scripts).
- fm_inflate/fm_deflate/fm_crc exist for ZIP. LHA needs none of the
  DEFLATE code: its codecs are self-contained.

## Goals / Non-Goals

**Goals:**
- Full read parity with ZIP for `.lha` and `.lzh`: browse, extract,
  integrity, progress/cancel, drag & drop - all through existing provider
  ops with zero UI changes for browsing.
- Read every LHA compression method in use and header levels 0-3.
- Create new `-lh5-` archives.
- Replace the single "Create Archive..." command with per-format commands
  derived from registered providers.
- Prove the LHA-contract requirement: `struct fm_provider_ops` gains no
  members.

**Non-Goals:**
- Modifying existing archives (any format): `FM_ERR_NOTSUP`, as ZIP.
- Multi-volume entries, entries over 4 GB, the experimental `-lh2-`/
  `-lh3-` methods and other archivers' methods (PMarc `-pm?-`, LHark's
  `-lh7-`): listed, refused on extraction.
- Writing with any method other than `-lh5-` (and `-lh0-` for empty
  files).
- Symbolic links (Unix level-2 entries) and MacBinary unwrapping: links are
  skipped, MacLHA entries are extracted as stored.

## Decisions

### D1: One provider, two extensions
`.lha` and `.lzh` are one format; `fm_lha_ops.claims()` scores both and
`archive_ext = ".lha"` (create-time default only). Alternative considered:
two providers sharing a codec core - rejected; it burns a registry slot for
a naming distinction and would make "create" offer `.lzh`.

### D2: Linear scan for listing, with implied-directory dedupe
LHA is header-then-data with no central directory. `readdir()` walks the
headers in order through a 512-byte window (`struct lsrc`, fm_zip's
`zsrc` shape), one entry per call; a listing never holds more than the
current header. Many archives (Amiga LhA level 0, MorphOS LhA) carry no
directory entries at all - "a/b/c" implies drawers a and a/b - so, as in
fm_zip, a small per-listing table of name hashes (64) lists each implied
drawer once. Entry names are cleaned the way lhasa does: empty and "."
parts dropped, ".." removes the part before it but never climbs above the
archive root, leading '/' ignored, ':' replaced - nothing extracts outside
the destination.

### D3: Codec modules
LHA's methods are LZ77 variants with static or adaptive Huffman codes; none
uses range coding (the earlier "shared range decoder" premise was wrong).
Modules:

| File | Contents |
|---|---|
| `fm_lha.c/h` | headers (levels 0-3, extended headers), listing, read and write sessions |
| `fm_lz5.c/h` | LZHUF decoder for `-lh4-`..`-lh7-`, `-lhx-` (one template: only the history size and the offset-table count width differ), and the MSB-first bit reader the other decoders share |
| `fm_lh1.c/h` | `-lh1-`: LZSS, 4K history, adaptive Huffman (lhasa's tree-update order exactly) |
| `fm_lzs.c/h` | LArc `-lzs-` (2K) and `-lz5-` (4K, pre-filled history) |
| `fm_lh5w.c/h` | `-lh5-` encoder |

`-lh0-`/`-lz4-` are copied straight from the window. Decoders pull packed
bytes on demand through a callback (so data arrives through the 512-byte
window across refills), resume a match that does not fit the caller's
buffer on the next call, and pass a negative source result (e.g.
`FM_ERR_CANCEL`) out of any call. lhasa is the reference port; delharc and
libarchive agree.

History sizes: the reference sources disagree (lhasa 16/64/128K for
lh5/6/7, libarchive 8/32/64K). The format itself bounds it: an offset code
p covers distances up to 2^p, p is at most 13/15/16/19 for lh5/6/7/x, so
the decoder's ring is exactly 8K/32K/64K/512K and an offset code beyond it
is corrupt data. All fixtures and lhasa's whole test corpus decode with
these sizes.

### D4: Handles, and one archive file handle shared
`FM_LHA_MAX_DIRS 6`, `FM_LHA_MAX_FILES 2`, static in .bss. Copying a tree
out of an archive holds one listing per level (fm_ops recursion), so the
listing table matches AmigaDOS's six levels (three, as in fm_zip, failed a
real Amiga archive five drawers deep). All listings, entries and stat()
of one archive share a single open file in the archive's own provider
(`struct lfh`, reference-counted, up to three archives at once), so depth
does not exhaust `FM_ADOS_MAX_FILES`; each keeps its own window and
seeks the shared handle before reading.

Decoder memory (state + history ring: 2.9K + 8-512K for LZHUF, 12.5K for
`-lh1-`, 4.2K for LArc) is taken with `fm_mem_alloc` when an entry is
opened and freed when it is closed, so nothing sits in the fixed pools: a
64K `-lh7-` ring for one entry at a time is affordable on 512K, a pool
reservation for it would not be; `-lhx-` (512K) simply reports "out of
memory" on small machines.

### D5: Write session = create-only, level-1 headers, -lh5-
The first write into "X.lha/..." while X.lha does not exist creates it
through the owning provider (as fm_zip). Entries get level-1 headers with
OS 'A' and the AmigaDOS protection byte in the attribute field (what Amiga
LhA writes; r/w/e/d inverted as in a FileInfoBlock); the directory part of
the name goes into extended header 0x02 (0xFF separators); drawers are
`-lhd-` entries. Files are packed with `-lh5-` - the dominant LHA method,
decoded by every LHA tool; `-lh4-` (named earlier) is the same stream
format with a 4K limit and nothing to gain. Empty files are stored as
`-lh0-`. close() re-reads the base header and patches packed size, size,
CRC-16 and its checksum; set_prot() patches the attribute byte; unlink()
cuts off only the last entry (cancel cleanup); flush() writes the 0 byte
that ends an archive - bytes after it (a cut-off entry longer than its
replacement; KS1.3 cannot shorten a file) are ignored by readers.

Encoder (fm_lh5w): LZ77 over an 8K window (4K history + 4K chunk, one hash
candidate per 3-byte prefix, as fm_deflate), commands of one or more
chunks per block, per-block Huffman tables with lengths limited to 16 bits
the way LHa does it, canonical codes in the order fm_lz5's tree builder
expects. Its ~41K is allocated per write session. Archives it writes are
extracted byte-identically by delharc and lhasa (check-lha-host.py).

### D6: Integrity = header checksum/CRC + data CRC-16 + sizes
Level 0/1 base headers carry a byte checksum, level 2/3 (and some level 1)
headers a CRC-16 in extended header 0x00; every entry carries a CRC-16 of
its data. The provider checks headers while listing and checks data CRC
and size at the end of each entry read, reporting `FM_ERR_BADARCHIVE` (the
partial file is removed by fm_ops). The "Test" command (FM_CMD_TEST) reads
every entry and so verifies all of it.

### D7: Menu split via provider enumeration
The command table has create-archive slots (`FM_CMD_PACK`..`PACK3`). At
startup each slot takes the k-th registered provider with an
`archive_ext` (`fm_provider_archiver(k)`, which replaces
`fm_provider_archive_ext()`), labelled "Create " + the provider's name
upper-cased + "..."; slots without a provider are hidden from the menus
and the context menu. The first slot keeps the old shortcut (RAmiga+P).
Registration order in main.c (zip, lha) gives "Create ZIP...", "Create
LHA...". A name typed into a create command must be claimed by that
command's provider. No format names appear in fm_ui.c. Alternative: three
hardcoded menu entries - rejected; it reintroduces the provider coupling
the interface forbids.

### D8: -lh2-/-lh3- are refused with a clear error
These are experimental LHA 2.x methods stored in ordinary headers (the
fixture is level 2), not a different header era. Research across lhasa,
libarchive, delharc, jslha, 7-Zip and the lha source drops found no
reference decoder, so per user decision entries using them are listed but
refused on extraction/test with "not supported". LHark's incompatible
`-lh7-` (level 1, OS byte ' ', which lhasa calls `-lk7-`) is refused the
same way instead of failing its CRC.

### D9: Tests - differential harness on the PC, then the emulator
- `tools/tests/lha-host/`: the real fm_lha.c + codecs built for the PC
  (zig cc) against a host-file provider (`lhahost.exe`), plus lhasa built
  as a library (`lhasa_x.exe`) as a second reference.
- `tools/tests/check-lha-host.py`: every fixture extracts byte-exact
  against the delharc manifests with read sizes 4096, 1 and 777 (matches
  straddling reads); damaged data/headers, truncation and non-LHA files
  are reported; archives fm_lha creates extract byte-exact with fm_lha,
  delharc and lhasa, protection bits round-trip, cancelled entries vanish;
  all 218 archives of lhasa's test corpus extract identically to lhasa (or
  delharc where lhasa's library stops early), apart from listed deliberate
  differences (symlinks, absolute paths, MacBinary, duplicate names).
- `tools/tests/make-test-lhas.py --adf` stages `adfdata/LhaTest` onto the
  test floppies for the emulator runs (t-lha.ps1, check-lha-adf.py).

## Risks / Trade-offs

- [Code size] The provider and codecs add ~20K code and ~11K .bss to the
  68000 build (exe 121K -> 142K), mostly the six listing windows and the
  inlined decoders. Measured in task 8.1.
- [LH7 subtlety] Resolved: lh6/lh7 are the LZHUF template with larger
  history; verified on independent real-world archives and lhasa's corpus.
- [Memory] Decoder memory per open entry (D4) comes from the free system
  memory when the entry opens; a failure is reported as "out of memory",
  never a crash.
- [fm_provider.h churn] The ops struct is unchanged; the registry helper
  `fm_provider_archive_ext()` became `fm_provider_archiver(k)` (D7).

## Migration Plan

Purely additive feature plus a menu-label change. No data migration. The
menu split changes one command into two; no preference or prefs-file
format is affected. Rollback = unregister `fm_lha_ops` in main.c (the
create slot then hides itself).

## Open Questions

- `-lh2-`/`-lh3-` remain refused (D8). Whether they can ever be supported
  depends on locating a verifiable reference decoder or sample archive; the
  user may investigate separately, and a future change can add coverage.
- Menu label source: settled - provider `name` upper-cased (D7).
