# Tasks: Amiga File Manager

## 1. Project skeleton and memory foundation

- [x] 1.1 Create `amiga/filemanager/` project (Makefile per `amiga/README-targets.md` conventions, CPU=68000 default, elf2hunk output, WinUAE debug config); verify it builds and runs a blank window under WinUAE KS1.3 512K config
- [x] 1.2 Implement startup capability detection (Kickstart/library version, `AvailMem` chip/fast per `amiga/memtest` pattern) and fixed-pool allocator sized from detected RAM; verify pool layout is printed/measurable and the binary boots with 512K in WinUAE
- [x] 1.3 Define the provider interface header (`fm_provider`: entry iteration, stat, read/write, attribute support mask) and common entry model carrying Amiga protection bits + size + date; verify it compiles standalone with no AmigaDOS- or ZIP-specific members (LHA-contract requirement)

## 2. AmigaDOS provider

- [x] 2.1 Implement volume enumeration from `DosList` (1.3-era APIs only); verify tree-root data shows DF0:/DH0: in WinUAE with mounted volumes
- [x] 2.2 Implement streamed directory iteration (`ExNext`-family) into the entry model with native protection bits; verify a large directory lists progressively and bits match what `Info` reports
- [x] 2.3 Implement file read/write/copy/move/rename/delete/create-directory through AmigaDOS with protection-bit checks and progress reporting hooks; verify each operation in WinUAE including delete-blocked-by-d-bit and cross-volume move

## 3. Core UI: window, treeview, pane, views

- [x] 3.1 Build the main window (Intuition, native Workbench styling, WB1.3-era menu structures) with File/View/Help menus and keyboard-shortcut dispatch; verify menus render and items disable contextually (no selection → Delete/Attributes disabled)
- [x] 3.2 Implement the custom treeview (computer root → volumes → directories, lazy expansion, node refresh); verify expanding nodes navigates the pane and refresh re-reads the filesystem
- [x] 3.3 Implement the browse pane with icon / list / detail views, drawn from the provider's streamed entries with fallback hand-drawn icons; verify all three views display a directory correctly on KS1.3
- [x] 3.4 Implement selection model (single, ctrl+click multi, select-all/clear) and status bar (path, entry count, volume free space where known); verify status updates on selection change

## 4. Operations UI and interaction

- [x] 4.1 Implement progress dialog framework (operation name, current item, overall progress, cancel with partial-file cleanup); verify cancelling a multi-file copy leaves completed files and removes the partial one
- [x] 4.2 Implement copy / move / rename / delete / create-directory commands with destination chooser and attribute preservation; verify each via menu, shortcut, and context menu in WinUAE
- [x] 4.3 Implement attribute editor dialog (r/w/e/d/p/a/h/s + archive) with provider support-mask filtering; verify setting/clearing bits round-trips losslessly on AmigaDOS entries
- [x] 4.4 Implement clipboard cut/copy/paste via the Amiga clipboard with a custom payload format (source provider + path + attributes); verify copy-paste between two directories preserves attributes
- [x] 4.5 Implement drag & drop from pane and drop-onto-treenode with the select-source → choose-destination flow; verify cross-volume drag copy shows progress and leaves source intact

## 5. Search, sorting, type associations

- [x] 5.1 Implement detail-view sorting (name/size/date/type, asc/desc, directories grouped) with column-header activation; verify sort order and direction indicator
- [x] 5.2 Implement streaming find-files (current dir + optional recursion) that streams matches into the pane and is abortable; verify recursive search of a large tree and mid-search abort
- [x] 5.3 Implement type-association handling: double-click opens directories, ZIP files hand off to the ZIP provider view, other types use the 1.3-era `.info`/tooltypes when present and fall back to a prompt otherwise; verify on KS1.3 and KS3.x in WinUAE
  - Verified 2026-12-21 at stock speed. KS1.3: drawers (double-click/Return), tool/project/drawer/disk icons, Open With prompt. KS3.2: drawers, Open With prompt, the no-icon.library fallback. Icon paths on KS3.x are not yet exercised: no 3.x icon.library is available (KS3.2 keeps it on disk and v34 does not initialise there); drop one into `amiga/winuae/k3x-extra/Libs/` to cover them.

## 6. ZIP provider

- [x] 6.1 Implement ZIP central-directory parsing with sequential (non-cached) entry enumeration behind the provider interface; verify a ZIP file browses as a directory-like location with streamed entries
  - Verified 2026-12-21 at stock speed on KS1.3 (`amiga/filemanager/tools/tests/t61-k13.ps1`, data from `make-test-zips.py`). Archives are locations `<file>.zip/...` and appear as tree nodes. Covered: explicit and implied directories, Amiga/Unix/MS-DOS attributes, an archive comment, 300 streamed entries, corrupt and non-ZIP files, a drawer named `*.zip`, and a stored entry copied out byte-exact. Deflated entries are refused until 6.2. The provider interface gained an optional `seek`.
- [x] 6.2 Implement inflate-based streaming read of ZIP entries with bounded buffers (32K window class) and progress; verify extraction of a single entry and of the whole archive
  - Verified 2026-12-21 at stock speed on KS1.3 (`amiga/filemanager/tools/tests/t62-k13.ps1` + `check-extract.py`). Covered: one 40K entry with the progress dialog, and the whole archive via Select All + Copy To (6 items including `sub/`). All files were byte-exact on the host, covering fixed, dynamic and stored blocks, 20K-back matches, window wrap and an empty file. A wrong CRC and corrupt data each give "damaged archive" with no partial file left. The 32K window comes from a new fixed pool, `FM_POOL_ARCHIVE` (34K, optional). Pools are now freed at exit (they leaked before); `Avail` is identical before and after a run.
- [x] 6.3 Implement ZIP creation from selected files (memory-lean deflate) and integrity testing; verify create-then-extract round-trip and corrupt-archive error reporting
  - Verified 2026-12-21 at stock speed on KS1.3 (`amiga/filemanager/tools/tests/t63-k13.ps1` + `check-pack.py`). Packing all of FILEMANAGER: (19 entries, 213K) produced a 121K `Test.zip` that Python's `zipfile` accepts, with every entry byte-exact. Test Archive reported "15 files intact". Extracting it again gave byte-exact files with their protection bits; s/p/no-d bits also survived a round trip. Damaged archives were reported as such: wrong CRC, corrupt data, a damaged directory and not a ZIP. A cancelled pack left a valid archive of the completed items. New: optional provider op `flush`, plus the commands "Create Archive..." (RAmiga+P) and "Test Archive" (RAmiga+Y). Deflate uses fixed Huffman over an 8K window, with a stored block whenever compressing doesn't help. Only new archives are written; existing ones are never modified.
- [x] 6.4 Verify the UI has no provider-specific branches: archive browsing, copy-in/out, delete, and attribute dialogs all route through the interface; verify by code review against the LHA-contract requirement
  - Reviewed 2026-12-21; the record and the LHA checklist are in design.md ("Provider-neutrality review"). Four branches were fixed:
    - CLI Here and running programs compared against the AmigaDOS provider; they now check the new `FM_ATTR_NATIVE` capability.
    - The tree and pane listed volumes through `fm_doslist`; they now use the new optional `roots` op.
    - Create Archive hard-coded ".zip"; it now uses the new `archive_ext` field.
    - Open inside an archive now says to copy the file out first.
  - Rechecked at stock speed on KS1.3: roots listed; Open and CLI Here inside an archive refused with the new messages; the prompt shows "(.zip)"; CLI Here on a disk drawer and opening an archive still work.

## 7. Enhancement paths and final verification

- [x] 7.1 Implement runtime-enhanced paths guarded by version/memory detection (larger caches, richer icons, 2.x/3.x menu niceties) with verified fallbacks; verify identical behaviour on KS1.3 512K and on a KS3.x/large-RAM WinUAE config
  - Verified 2026-12-21 (`amiga/filemanager/tools/tests/t71.ps1`) on KS1.3 512K and on `A1200-KS32.uae`, which now has 2 MB chip + 8 MB fast. Behaviour is the same on both; only the presentation and the memory use differ.
    - **Detection:** the Kickstart era now comes from exec's version (`KickTagPtr` was unreliable). New flags: `bigmem` (≥ 1 MB free, chip + fast) scales the caches; `enhanced` (KS2.0+ and `bigmem`) turns on the richer presentation.
    - **Larger caches:** with `bigmem`, the entries and tree pools grow ×4. All pools now come from any memory, so they move to fast RAM where it exists (KS3.2: all four in fast). The KS1.3 baseline is unchanged: base sizes, chip, `kick=1 big=0 enh=0`.
    - **2.x/3.x menus:** on intuition ≥ 37 the menus come from GadTools, laid out for the screen; on 39+ they use New Look via `WA_NewLookMenus`. The classic strip remains the fallback, and KS1.3 still shows it. Checkmarks and shortcuts work through both.
    - **Richer icons (`enhanced` only):** archives (any file a provider browses), scripts (s bit) and `.info` files get their own hand-drawn icons; the baseline keeps the plain page. Real `.info` imagery was not used: it would cost a disk read per entry on floppies.
- [x] 7.2 Build the three CPU targets (68000/68030/68060) and verify the binary runs on all three WinUAE configs; run a scripted smoke pass of browse → copy → attribute → ZIP extract on each
  - Verified 2026-12-21. Script: `amiga/filemanager/tools/tests/t72.ps1`; host check: `check-smoke.py`.
    - Builds: 68000 at `-Os` (95K) on `A500-512K.uae`; 68030 at `-Ofast` (194K) on `FM-A500-030.uae`; 68060 at `-Ofast` (188K) on `FM-A4000-060.uae`. Built with `tools/make-adf.ps1 -Cpu all`, each CPU with its own `obj/` folder and boot floppy. The two FM configs are test copies of the user's accelerator configs; the originals are untouched.
    - Smoke pass, identical on all three: browse a drawer and `deflate.zip`, extract `dynamic.txt` (40K, deflated), copy it to the floppy root, set s+p. Both copies were byte-exact on the host, with protection `-sp-rw-d`.
  - Found and fixed: every 020+ build crashed right after opening its window. With `-ffunction-sections`, tail calls become `bra.l` with `R_68K_PC32` relocations. A spurious `R_68K_32` at the same offset made `elf2hunk` relocate the branch displacement. Fixed with `-fno-optimize-sibling-calls` for 020+, and `make-adf.ps1` now refuses any `R_68K_PC32` in code. Recorded in `amiga/README-targets.md`.
  - Not run on a 68030: this WinUAE build crashes on start with any 68030 CPU, including `A500-030-FPU.uae`. The 68030 build was run on a 68020 instead, which has the same user-mode instruction set. A CPU guard makes the 020+ builds refuse a plain 68000.
- [x] 7.3 Final memory audit: confirm peak chip usage on the 512K config leaves headroom and no hot path allocates dynamically; record measured cache sizes against design.md open questions
  - Done 2026-12-21. Answers are in design.md under "Answers from the final memory audit"; the session script is `amiga/filemanager/tools/tests/t73.ps1`.
    - **Chip on 512K:** a 70.6K pool total; 292K free after loading; low-water 204K; largest free block never below 173K.
    - **Cache sizes:** pane 163 entries and tree 81 nodes (×4 = 655 / 327 with at least 1 MB free).
    - **No dynamic allocation in hot paths:** the program's own `AllocMem` runs only once, at startup.
  - Found and fixed:
    - **Stack overflow:** the program used about 4K of the KS1.3 CLI's default 4000-byte stack. It now runs on its own 16K stack, chip RAM on 1.x, after a fast-RAM stack corrupted memory on KS1.3 (Guru 81000009).
    - **Debug output:** `KPrintF` serial output is now debug-only (`DEFS=-DFM_KPRINTF`).
  - Re-checked on all four configs: the full session or a clean exit with the report, plus the 68030 smoke pass.
