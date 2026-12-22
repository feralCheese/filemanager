# Tasks: LHA -lh2- and -lh3-

## 1. Decoders

- [x] 1.1 `fm_lh2.c/h`: -lh2- (dhuf.c dynamic Huffman, growing offset tree) and -lh3- (shuf.c static blocks), the decode loop with matches resumed across reads; share fm_lz5's canonical tree builder. Verify: the two UNLHA32 fixtures extract with their header CRC-16 and size. Done: host, reads of 4096/1/777 bytes.
- [x] 1.2 Wire into `fm_lha.c` (method table, per-entry decoder memory); `-lh2-`/`-lh3-` no longer NOTSUP. Verify: listing and Test on the fixtures.

## 2. Reference checks

- [x] 2.1 `tools/tests/lha-host/lhaunix/`: LHa for UNIX's decoders built for the PC (shim `lha.h`, `ref.c`), plus stream makers for both methods. Verify: the fixtures decode identically with LHa for UNIX and fm_lha. Done.
- [x] 2.2 check-lha-host.py "lh2/lh3" section: large generated streams (text, random, zeros, program code; -lh2- and -lh3- with two block layouts) decode identically with LHa's decoders and fm_lha; 60 randomly damaged copies of each method fail cleanly. Done: PASS (largest stream 583K: 254K codes, 114K matches - adaptive tree rebuilds reached).

## 3. Amiga

- [x] 3.1 `lh3.lzh` added to the LhaTest drawer on the floppies. Verify: Test Archive "Test OK" on lh2.lzh and lh3.lzh on the stock A500 (KS1.3, 512K). Done.
- [x] 3.2 030 and 060 builds: Test Archive on lh2.lzh and lh3.lzh (smoke). Done: FM-A500-030 (KS1.3) and FM-A4000-060 (KS3.1), "Test OK: 1 files intact" for both files on both.
