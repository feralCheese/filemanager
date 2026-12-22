# Tasks: LHA provider

## 1. Scaffold and contract proof

- [x] 1.1 Create `fm_lha.c`/`fm_lha.h` (design D1/D2 module shape): `fm_lha_ops` registration in main.c, `claims()` scoring `.lha` and `.lzh`, `error()` messages, `archive_ext = ".lha"`, static session tables in .bss. Verify: build succeeds for all Makefile targets; a `fm_selftest` addition or equivalent check confirms `fm_provider_for_path("DF0:x.lha/")` and `...x.lzh/...` route to lha (the archive file itself stays with its drawer's provider, as for ZIP) while `struct fm_provider_ops` is unchanged (contract proof, design Goals). Done: self-test build on KS1.3 "lha.route: PASS" (the first version expected "DF0:x.lha" itself to route to lha, against the ZIP path convention; corrected).
- [x] 1.2 Fixture harness (design D9): download reference tooling/fixtures into `C:\RetroDev\tools` (approved; real-world archives from the inventory in files/lha-format-reference.md plus a reference decoder such as delharc/lhasa for differential verification), and a PC-side generator script (alongside `tools/tests/make-test-zips.py`) producing one archive per unified-header method (lh0, lh1, lh4, lh5, lh6, lh7, lzs) with expected entries and extracted reference output recorded at generation time. Verify: `check-fixtures` runs clean; every fixture (generated and real-world) opens in the reference decoder with the expected entries.

## 2. Bit reader and LZHUF (unblocks everything else)

- [x] 2.1 Shared incremental MSB-first bit reader in `fm_lz5.c/h` (design D3; LHA uses no range coding - the original "range decoder" wording was wrong): byte-at-a-time feed with on-demand refill through a source callback, a negative source result (cancel) propagated and sticky. Verify: fm_selftest decodes the lhasa `-lh5-` test vector with 512-byte and 1-byte feeds and 7-byte output requests to identical bytes, and a truncated stream stops short. Done: self-test build on KS1.3 "lz5.512/1byte/truncated: ok, lz5.codec: PASS"; host differential runs (reads of 4096, 1 and 777 bytes) match the references byte for byte.
- [x] 2.2 LZHUF decode `-lh4-`/`-lh5-` (fm_lz5): per-block Huffman tables, 8K history, matches resumed across calls, expected-size and CRC-16 enforcement, `FM_ERR_BADARCHIVE` on damage. Verify: differential extract on lh4 and lh5 fixtures incl. real-world Amiga LhA archives. Done: check-lha-host.py; on the stock A500 (KS1.3, 512K) Test Archive OK on lh4/lh5, a five-level Amiga archive (deep.lha) browsed and copied out byte-exact (check-lha-adf.py).
- [x] 2.3 Encoder (design D5): `-lh5-` (not `-lh4-`: same stream format, `-lh5-` is the dominant method) in `fm_lh5w.c/h`, streaming through the provider write session. Verify: archives packed by fm_lha extract byte-identically under the reference decoders; protection bits and directory structure preserved. Done: host - delharc and lhasa extract fm_lha's archives byte-exact, protection round-trips, empty drawers become `-lhd-` entries; A500 - New.lha (143748 -> 89904 bytes) made with "Create LHA" extracts byte-exact with delharc and lhasa and carries each file's protection byte; 030 build likewise. (Dates: entries get the packing time, as fm_zip; KS1.3 cannot set file dates on extraction.)

## 3. Stored and LZSS methods

- [x] 3.1 `-lh0-`/`-lz4-` (stored) and `-lh1-` (LZSS + adaptive Huffman, fm_lh1 - not RLE) with size/CRC enforcement. Verify: differential extract on lh0/lh1 fixtures; a damaged entry reports `FM_ERR_BADARCHIVE`. Done: host; A500/030/060 Test Archive OK on lh0/lh1, crcbad.lha "damaged archive" on all three.
- [x] 3.2 `-lh2-`/`-lh3-` (design D8: experimental methods in ordinary headers, not a separate header era) listed but refused with `FM_ERR_NOTSUP`, no decode. Verify: extracting/testing the fixture reports "not supported" and the UI remains usable. Done: A500 and 060 "Test: LICENSE.MIT - not supported"; host check. Coverage remains an Open Question in design.md.

## 4. Larger histories and LArc

- [x] 4.1 `-lh6-`/`-lh7-`/`-lhx-`: the LZHUF template with 32K/64K/512K history (fm_lz5; no separate fm_lh7 module was needed - design D3). Verify: differential extract on generated AND independently-sourced real-world fixtures. Done: host (lh6 Amiga LhA 2.12, lh7 Explzh and LHa for UNIX, plus lhasa's whole corpus); A500 copies gpl-2 out of lh7.lzh byte-exact with its 64K history allocated on 512K.
- [x] 4.2 LArc `-lzs-` and `-lz5-` in `fm_lzs.c/h` (the earlier "Squash" naming was wrong). Verify: differential extract on the lzs fixture. Done: host (and lhasa's larc333 corpus archives); Test Archive OK on A500 and 060.

## 5. Provider read integration

- [x] 5.1 Listing: `opendir`/`readdir`/`closedir` one header per call through the window, header levels 0-3, extended headers, checksum/CRC validation, implied drawers listed once, names cleaned (no ".." escape). Verify: an emulator smoke test browses fixture archives in a pane and tree and lists every entry; a non-LHA file and an unsupported entry are refused and the UI stays usable. Done: A500 browse of LhaTest (archives as tree nodes, Folder.lha a drawer), deep.lha five levels in tree and pane, Properties card on an entry (size, packed size, date, protection); notlha.lha "damaged archive"; host corpus: 212 of 218 lhasa test archives identical to a reference, 6 deliberate differences documented.
- [x] 5.2 File access: `open`/`read` with per-entry decoders (memory per open entry, design D4), expected-size + CRC-16 enforcement, `stat`/`claims` for entry paths, Test command. Verify: whole archives extract per method; Test passes on each fixture and reports damage. Done: see 2.x-4.x; listing/entry handles share one archive file handle so deep trees copy out (FM_LHA_MAX_DIRS 6).

## 6. Provider write integration

- [x] 6.1 Write session end-to-end: `mkdir` on `<name>.lha/` starts creation, `open(WRITE)`/`write` append level-1 headers + data, `close` patches sizes/CRC, `set_prot` the attribute byte, `flush()` writes the end-of-archive byte, cancel cuts the partial entry off (design D5). Verify: archives from multi-file selections incl. drawers; cancelling leaves no archive behind; existing archives refuse modification. Done: host pack/packcut/"existing archive is not modified"; A500 "Packed 2 of 2" (C drawer + exe), Esc during a pack -> "Packed 0 of 1 - cancelled" and no Cancel.lha left.

## 7. UI: per-format create commands

- [x] 7.1 Replace "Create Archive..." and `fm_provider_archive_ext()` with provider enumeration (design D7): create slots filled from `fm_provider_archiver(k)`, labelled "Create " + provider name upper-cased, hidden when no provider; the name must be claimed by that command's provider. Verify: both commands in the File menu and context menu; each creates a working archive; existing-name conflict refused. Done: KS1.3 classic menu and KS3.2 GadTools menu show "Create ZIP... (RAmiga+P)" and "Create LHA..."; context menu shows both; prompts "Create LHA"/"Archive.lha" and "Create ZIP"/"Archive.zip"; both packed. Properties names .lha/.lzh files "LHA archive" (provider name).

## 8. System validation

- [x] 8.1 Budget and memory check: decoder/encoder memory per operation (design D4), report build on the stock A500, full checks. Verify: no regression against the memory report shape; checks green; `openspec validate lha-provider` passes. Done (A500 KS1.3 512K, -Report build, lh7 Test + 142K Create LHA + quit): pools unchanged (70656, archive 50176/49728 used), chip free at start 217K, low-water 57K, largest block low 42K, stack peak 3328 of 16384, clean exit; host check-lha-host.py PASS; 68000 exe 121K -> 142K (+20K code, +11K .bss: six listing windows, decoders); A500/030/060 smoke PASS.
