# STATUS 2026-12-22 (Claude): change COMPLETE - all 14 tasks done and verified

Everything below is Qwen's handover as written; it is kept for history. What
happened next is in tasks.md (per-task "Done:" notes) and design.md (rewritten
decisions). Corrections to the notes below: LHA has no range coder; -lh1- is
LZSS + adaptive Huffman (fm_lh1), not RLE; the LZHUF ring is 2^(np-1) (8K/32K/
64K/512K for lh5/6/7/x), offbits 4 for lh4/5 and 5 for lh6/7/x (h1_lh7 decodes
with 5 - the "offbits=4" note was wrong); creation writes -lh5-; -lh2-/-lh3-
are methods in ordinary headers, refused at extraction. Host harness:
tools/tests/check-lha-host.py (fixtures, damage, packing, lhasa corpus).

---

# HANDOFF — LHA/LZH provider (fm_lz5.c) — taken over from Copilot 2026-12-22

OpenSpec change: `openspec/changes/lha-provider/` (schema: spec-driven, 2/14 tasks done).
Project: `C:\RetroDev\projects\amiga\filemanager`.
This note covers task **2.1** (LZ5/LH5–LH7 codec `fm_lz5.c`) which is essentially DONE pending guest validation.

## Status

- `fm_lz5.c` decodes **all six host fixtures to the exact ground truth** (gpl-2, 18092 bytes,
  SHA256 `8177F97513213526DF2CF6184D8FF986C675AFB514D4E68A404010521B880643`, CRC32 4E46F4A1):
  - h0_lh4 (14/4), h0_lh5 (14/4), h1_lh5 (14/4) — MATCH
  - h0_lh6 (16/5), h0_lh7 (17/5) — MATCH
  - h1_lh7 — MATCH via rebuilt `h1_lh7.data.raw`; verified by subagent with **ringbits=17,
    offbits=4** (open question: this archive's offsets may fit in 4 bits — the provider should
    accept the offset width the header/decoder config implies; re-confirm offbits for lh7 when
    wiring task 2.2)
- The long "lh6 1-bit divergence" mystery was **NOT a codec bug**: the host test driver
  `fmzdrv.c` had `fm_lz5_begin(&dec, feed, NULL, ring, 14, 4)` **hardcoded** (ringbits/offbits
  args parsed only into a dummy). After fixing the driver to honour argv[3]/argv[4] and malloc
  a `1<<ringbits` ring, lh6/lh7 decoded first try. **No further codec changes needed.**
- Remaining for 2.1: remove temporary debug prints from `fm_selftest.c` (the `out_hex` +
  `"lz5.dbg"` block), build selftest ADF for a500 / a500_030 / v4
  (`retrpdev-amiga_build` tool or the winuae send-keys flow used earlier), confirm
  `lz5.codec: PASS` on guest, then tick task 2.1 in `tasks.md`.

## Four fixes made to fm_lz5.c (all verified on host)

1. `fill()`: per-byte `s->nbits += 8` inside the OR loop; `want = (32 - nbits) >> 3` capped to 4;
   loop guard `got < r && s->nbits <= 24`; `if (r > want) r = want;`. (Refill previously OR'd
   every byte at the same shift.)
2. `tree_build()`: `unsigned int end = alloc;` passed to `tree_expand` so the whole pending
   queue is expanded (was `end = pos`, which starved the queue → "BUILD overflow len=10").
3. `read_len()`: the 7-extension loop must continue **past 7 and consume the terminating 0 bit**
   (matches lhasa `read_length_value`; 8 = "111 1 0", 5 bits). Previously broke at len==8
   one bit short per extended length.
4. `fm_lz5_run()`: clean stop — if a start_block hits end-of-stream with `n > 0`, return `(int)n`
   instead of erroring (trailing-block ambiguity); error only when `n == 0`.

## Decoder configs (lhasa is authoritative)

- `-lh4-` uses the `-lh5-` template: HISTORY_BITS 14, OFFSET_BITS 4 (`lh5_decoder.c` defines both).
- lh6 = 16/5, lh7 = 17/5, lhx = 20/5. Ring size passed to `fm_lz5_begin` = `1 << ringbits`
  (lhasa convention `2^H`; delharc uses `2^(H-1)`; ours is a superset, fine).
- Code-table lengths (symbol−2 in `read_code_table`) have NO extensions; only temp-table and
  offset-table lengths use the 7-extension `read_len`.

## Fixture extraction pitfalls (level-0 vs level-1 headers)

- Level-0 (h0_*): header 2 bytes (hs+csum) + 19-byte base + 1-byte namelen + name + 2-byte
  member CRC-16 → **data at offset 29** (namelen=5). csize/osize LE32 at bytes 7/11.
  (`delharc/src/header/parser.rs` is the normative reference.)
- **Level-1 (h1_lh7.lzh)**: header_size byte0 = 0x1e (30), level byte20 = 1; there is a
  extra-header chain between the base header and the compressed data, and csize (6851)
  **includes** the extra headers. Data starts at **archive offset 51** (30-byte base header +
  `05 00` first_header_len=5 + three 19-byte level-1 blocks 0x50/0x51/0x54; file has a single
  trailing 0x00). The old `h1_lh7.raw` in the debug dir was mis-sliced (started at 29, also
  3 bytes short at the end) — **use `%TEMP%\lz5dbg\h1_lh7.data.raw`** (6832 bytes, matches
  ground truth). Ground-truth extract kept at `%TEMP%\lz5dbg\gt_h1lh7\gpl-2`.
  Caution: a misaligned slice can decode to 18092 zero bytes without erroring (degenerate
  tree emits literal 0s) — always compare SHA256, not just output length.
- h0_lh6.raw == h0_lh7.raw byte-identical (fixtures intentionally identical; lh6.bin == lh7.bin
  in lhasa's test vectors). h0_lh5.raw == h1_lh5.raw.

## Host test tooling (all in `%TEMP%\lz5dbg` = C:\Users\fergu\AppData\Local\Temp\lz5dbg)

- Session files (durable): `c:/Users/fergu/.copilot/session-state/6e1e327c-c9a5-4cc7-98cb-903ec772b60a/files/`
  - `fmzdrv.c` — host driver, **now fixed** (parses ringbits/offbits/chunk/want argv, mallocs ring).
    usage: `fmzdrv.exe <in.raw> <out> <ringbits> <offbits> <chunk=0> <want=18092>`
  - `lz5ref.c`, `hoststub\exec\types.h` — lhasa harness + Windows stubs; `fm_lz5dbg.c` instrumented copy (stale, regenerable).
- Builds (via `python -m ziglang cc`, i.e. pip ziglang):
  - my codec: `python -m ziglang cc -IC:\RetroDev\projects\amiga\filemanager -I<files>\hoststub <files>\fmzdrv.c C:\RetroDev\projects\amiga\filemanager\fm_lz5.c -o fmzdrv.exe`
  - lhasa ref: harness `lz5ref.c` + `lhasa-dbg\*.c` with `-I lhasa-dbg -I lhasa-dbg\public`
    (lhasa-dbg is a heavily-traced copy; plain reference sources in `C:\RetroDev\projects\src-research\lhasa\lib`).
- Ground truth extraction: `C:\RetroDev\projects\src-research\delharc\target\release\examples\extract_all.exe`
  (note: `examples\` subdir; NOT cargo-built on PATH). `%TEMP%\lh5chk\gpl-2` is the reference file.
- PowerShell quirks: run exes as `cmd /c ".\fmzdrv.exe ..."`; `2>` redirection writes UTF-16;
  gate with `if ($?)` because zig stderr causes cosmetic NativeCommandError.

## Next tasks (2.2 → 2.3, then 3+)

1. Finish 2.1 as above (selftest cleanup + guest run + tick checkbox + `openspec` progress).
2. 2.2: decode provider integration into the filemanager + differential extract vs the delharc
   manifests in `tools\tests\lha-fixtures\reference\*.extract.txt`. Note the offbits question
   above (h1_lh7 verified with 17/4, h0_lh7 with 17/5 — confirm which width the format/header
   actually dictates before hardcoding per-method configs).
3. 2.3: per tasks.md. lh2/lh3 must be refused with a clear error (kept as an OPEN QUESTION in
   the design notes per user — they may get Claude to revisit that separately).
4. Housekeeping: debug dirs `%TEMP%\lz5dbg`, `obj/st2`, `out/st2`, `FM-selftest.uae` etc. can be
   cleaned; session sqlite todo `range-decoder` should be set to done after 2.1 validates.

## Scope reminders (from user)

- All LHA methods day one, no exceptions — no user-facing "not supported" on lh4/lh5/lh6/lh7/lhx.
  lh2/lh3 refuse cleanly (clear error message).
- .lzh/.lha files must be extractable AND browseable with the same UX as ZIP.
- Context menu "Create Archive" is replaced by two options: Create ZIP, Create LHA (LHA and LZH
  treated as the same format — read side accepts .lzh transparently).