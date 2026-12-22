# Proposal: LHA provider

## Why

Most Amiga software is packaged as LHA (or LZH — the same format under the
PC-era extension), but the file manager only understands ZIP. Users would
hit `FM_ERR_NOTSUP` on the predominant archive format of the platform. The
provider interface was deliberately designed so an LHA provider can slot in
without UI changes; this change delivers it.

## What Changes

- New **LHA provider** (`fm_lha`) with full read parity to the ZIP provider:
  streamed directory-like browsing, extract of single entries or whole
  archives, integrity checking (LHA per-header checksum), progress and
  cancel. Reads go through the host provider's windowed file access, like
  `fm_zip`.
- **Every LHA compression method in use supported for reading**, header
  levels 0-3: stored (`-lh0-`), LZSS + adaptive Huffman (`-lh1-`), LZHUF
  (`-lh4-`/`-lh5-`/`-lh6-`/`-lh7-`/`-lhx-`), and LArc's `-lzs-`/`-lz5-`/
  `-lz4-`, each entry checked against its CRC-16. The experimental
  `-lh2-`/`-lh3-` methods are refused with a clear not-supported error: no
  reference decoder could be located in any researched source, so an
  implementation could never be verified (tracked as an open question in
  design.md). Multi-volume entries are also refused with `FM_ERR_NOTSUP`,
  per the ZIP precedent.
- **Creating new archives**: supported with one method, `-lh5-` (the
  dominant LHA method, read by every LHA tool); existing archives are
  never modified, mirroring the ZIP provider's write rules.
- **Extensions**: the provider claims `.lha` and `.lzh` for browsing and
  extraction. Only `.lha` is suggested when creating.
- **BREAKING (menu change)**: the "Create Archive..." menu item is
  replaced by per-format entries — "Create ZIP..." and "Create LHA..." —
  enumerated from registered providers that declare an `archive_ext`. The
  UI contains no format-specific branches.
- Test harness: per-method differential tests extract each fixture with
  the reference implementations and compare output; fixtures for every
  method are generated with a reference archiver.

## Capabilities

### New Capabilities

(none — LHA requirements extend the existing provider capability)

### Modified Capabilities

- `filemanager-providers`: add the LHA provider requirements — browsing
  `.lha`/`.lzh` as directories, extraction, integrity checking, creating
  new `-lh4-` archives, the complete read-side method and header-format
  scope, and the refusal cases. The existing "future LHA provider"
  extension requirement is now fulfilled and is superseded by the concrete
  requirements.
- `filemanager-operations`: the archive-creation requirement changes —
  instead of one "Create Archive" flow using the first archive-capable
  provider, the UI offers one create command per registered archive
  provider (ZIP, LHA), each naming its own default extension.
- `filemanager-browsing`: the archive-properties behaviour is generalised —
  a properties card on an LHA/LZH file shows its type (e.g. "LHA archive")
  in the same way ZIP files show "ZIP archive". Browsing icons and archive
  markers already cover archives generically; no change expected there.

## Impact

- New source: `fm_lha.c`/`fm_lha.h` (headers, listing, read session,
  write session), plus codec modules `fm_lz5` (LZHUF decoder + shared bit
  reader), `fm_lh1`, `fm_lzs` (LArc) and `fm_lh5w` (`-lh5-` encoder);
  `fm_crc` gains CRC-16 and `fm_sys` per-operation memory
  (`fm_mem_alloc`).
- `main.c`: register `fm_lha_ops` (3 of `FM_MAX_PROVIDERS` used).
- `fm_ui.c`: menu table and the `cmd_pack` flow become per-provider;
  `fm_provider.c`'s single-`archive_ext` helper is superseded by iterating
  `fm_provider_list()`.
- `fm_provider.h`: expected unchanged — this change is the proof of the
  LHA-contract requirement (no ZIP/AmigaDOS-specific members needed).
- Tests: new differential extract/pack checkers plus real-world fixture
  archives under `tools/tests`, alongside the existing ZIP harness.