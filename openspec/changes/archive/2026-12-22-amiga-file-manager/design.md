# Design: Amiga File Manager

## Context

See proposal.md for motivation and scope. Constraints that shape this design:

- **Hard memory floor**: stock A500, 512K chip RAM, no fast RAM. After Workbench 1.3 is resident and a Workbench screen exists, roughly 150–200K remains for the entire program (code, UI, caches, archive scratch buffers). Every buffer is either allocated upfront from fixed pools or streamed.
- **API floor**: Workbench 1.2/1.3 era only — old menu structures, `DosList`/`ExNext`-family APIs, no `icon.library` v38+, no 2.x/3.x convenience calls. One binary from Kickstart 1.3 up to Vampire V4 (68060, MBs of RAM), with runtime detection of `SysBase` version and `AvailMem()` to unlock extras.
- **Existing toolchain** (amiga/README-targets.md): C via m68k-amiga-elf GCC 15, `elf2hunk`, Makefile with `CPU=68000` (default) / `68030` / `68060` targets, WinUAE+GDB debug configs already wired. The `amiga/memtest` project already demonstrates the runtime memory-detection pattern.
- **No native treeview or dual-pane gadget exists on any Amiga OS version** — these are custom-drawn on all targets.
- Archive formats: ZIP (central directory at end of file — cheap to enumerate) and LHA/LZH (inline directory data — potentially large on 512K). LHA is deferred to a later phase but its provider must fit the same interface.

## Goals / Non-Goals

**Goals:**
- A single HUNK binary that runs correctly on a stock A500 (KS1.3, 512K) and enhances itself on newer systems.
- UI layer that is written once against the provider interface and never learns whether it is looking at a disk or an archive.
- Deterministic chip-RAM usage: predictable footprint, no fragmentation-driven failure during long sessions.
- Lossless attribute handling for AmigaDOS entries (all 9 protection bits + archive flag round-trip).

**Non-Goals:**
- Bookmarks/favourites, undo of destructive operations, transparent LHA browsing, second treeview — all explicitly deferred.
- Non-Amiga ports (the provider interface may hint at reuse; nothing is abstracted for it yet).
- Workbench replacement behaviour (replacing WBOpen, superseding Workbench menus) — this is an application, not a shell.

## Decisions

### D1: WB1.3 API baseline with runtime enhancement
Code against 1.3-era APIs (old `Custom.Menu`/`NewMenu`-era structures, `DosList` walking) as the guaranteed floor; at startup detect Kickstart version (`SysBase`/`ExpansionBase` library versions) and available memory, then enable larger caches, richer icons, and 2.x/3.x niceties when present.
**Why**: "works on all Amigas" includes the genuinely stock machine, which can only run WB1.3 (WB2.0+ needs 1MB). Coding two binaries or requiring 1MB was rejected: one binary, one codebase.
**Cost accepted**: every enhanced feature needs a baseline fallback path.

### D2: Raw Intuition + BOOPSI, native Workbench look
No GUI toolkit (MUI rejected: MUI 4 is far too heavy for 512K; classic MUI still costs chip and drags resources). Windows, menus, gadgets and the treeview are built directly on Intuition/BOOPSI; the app draws with system fonts and the Workbench palette so it feels native and costs almost no extra chip for resources. Fallback icons are drawn in code for environments lacking icon resources.
**Why**: cheapest chip footprint, authentic look, and the treeview/panes are custom-drawn anyway on every OS version.

### D3: VFS provider layer, designed in from day one
All browsing and file operations go through a provider interface (`fm_provider`: open/iterate entries, stat, read/write, attribute support mask, archive-capability flags). First release ships two providers: AmigaDOS (volumes via `DosList`, `ExNext`-family, native protection bits) and ZIP (central-directory enumeration, inflate/deflate streaming, extract/create/test). The UI has zero provider-specific branches.
**Why**: the user wants archives to appear as browsable locations; designing the layer now avoids a retrofit. ZIP-first because its central directory makes enumeration nearly free in memory; LHA's inline directory data is the 512K-hostile case and lands as phase 2 behind the same interface.
**Alternatives**: flat archive dialogs only (rejected — less capable); all providers before first ship (rejected — delays usability and risks never shipping).

### D4: Native protection bits as the primary attribute model
The common entry model carries the Amiga protection bits (r/w/e/d/p/a/h/s + archive flag), size, and date natively; AmigaDOS maps 1:1. Friends (rwx-style) are presentation only. Attribute dialogs show the provider's supported subset (support mask in the interface).
**Why**: matches every native Amiga tool, keeps copy/move lossless, and avoids a reduced model that cannot round-trip.

### D5: Fixed chip-memory pools at startup; stream everything
At startup the program allocates fixed pools from the largest contiguous chip block it can get: file-entry cache (size scales with detected RAM), treeview node buffer, sort scratch, progress/dialog buffers, ZIP inflate window (32K) + deflate buffers, and a clipboard payload area. Directory walks and archive reads/writes stream through these; there is no dynamic `AllocMem` in hot paths. Cache sizes are tuned from measurements taken with the `memtest` pattern (`AvailMem(MEMF_CHIP|MEMF_TOTAL)`).
**Why**: deterministic footprint, no fragmentation failure over long sessions; the 512K budget forces upfront budgeting anyway, so determinism is nearly free.

### D6: One treeview, single navigation source
A single treeview (computer root → volumes → directories) drives the current directory; the browse pane offers icon/list/detail views of the current directory (and parent). Cross-directory/cross-volume transfer uses the select-source → choose-destination flow (Workbench-style drag & drop semantics), not two simultaneously visible locations.
**Why**: halves the pane/tree UI work under a tight budget and matches the era's familiar interaction. A second treeview on RAM-rich systems is a noted stretch goal, not committed.

### D7: C with the existing m68k-amiga-elf GCC toolchain
Same Makefile pattern as `amiga/hello` (CPU=68000 default; 030/060 variants), `elf2hunk` output, WinUAE+GDB debug configs reused. Runtime CPU detection (`AttnFlags`) per README-targets so one binary behaves on A500/030/V4.
**Why**: the workspace's Amiga tooling, tasks, and docs all assume this path; asm would fragment the build for no benefit at this code size.

### D8: Streaming search, no result caching
Find-files walks via the provider and streams matches into the pane as discovered (bounded result display), abortable via user input poll. No result-set buffer beyond the display window.
**Why**: a cached result set on 512K is a memory trap; streaming fits D5 and makes cancellation trivial.

## Risks / Trade-offs

- [512K budget is tight; UI + caches + ZIP scratch may not fit] → Measure early: a minimal windowed skeleton runs first (tasks phase 1), `AvailMem`-scaled pools, and the entry cache degrades to "display-as-you-scroll" re-walk mode on tiny budgets.
- [LHA phase may expose interface assumptions] → The LHA-contract requirement exists precisely to force provider-neutrality review before phase 2 starts; ZIP implementation must not leak into the interface.
- [Big ZIP central directories could still exceed memory] → ZIP enumeration is sequential over the central directory; no full-directory cache needed — stream entries like AmigaDOS `ExNext`.
- [Cross-volume drag & drop is a two-step flow, less slick than two-tree DOpus] → Accepted trade (D6); drop-onto-treenode remains direct; second tree noted as enhancement path.
- [WB1.3 menu/API differences are easy to get subtly wrong] → All UI code paths compile against 1.3-era headers only; 2.x/3.x paths are guarded behind runtime version checks, never linked unconditionally.
- [ZIP write/create needs deflate quality vs speed vs memory tuning for a 68000] → Start with a simple, memory-lean deflate (static or fixed-Huffman, small window); optimise later only if measurements demand.
- [Testing matrix is wide (KS1.3 floppy, HDD, 030, V4)] → Phased: everything is developed and tested primarily under WinUAE KS1.3 512K configs first, enhancement paths tested second.

## Migration Plan

N/A — greenfield project under `amiga/filemanager/`. Rollback = delete the directory; nothing existing is modified.

## Open Questions

- Exact cache sizes (entries per pane, tree depth, search window) — tuning values, settled by measurement in phase 1–2, not spec-changing.
- ZIP deflate level/memory tradeoff final numbers — same, performance tuning.
- Whether a second treeview ever ships as a Vampire-end enhancement — stretch goal, out of current scope.

### Answers from the final memory audit (task 7.3, 2026-12-21)

Measured with the exit report (`memory audit:` lines). The stock A500 figures come from a full session: inflate, a 300-entry archive, Create and Test Archive, recursive Find, dialogs and a clipboard paste.

- **Cache sizes.**
  - Stock A500: 8K / 4K pools give a pane cache of 163 entries (50-byte entries) and 81 tree nodes. Sort and selection cover 163 entries; bigger drawers list in disk order, re-streamed as you scroll.
  - With at least 1 MB free (`bigmem`, any Kickstart): the pools grow ×4, to 655 entries and 327 nodes.
  - Search results share the pane cache. The search directory-name pool is 2K.
- **Chip headroom on 512K.**
  - Exe: 97.6K loaded (code 62.6K, data 4.2K, BSS 33.2K).
  - Pools: 70.6K, of which the archive pool is 49K (inflate 33.3K, deflate 16.4K).
  - Own stack: 16K.
  - Free chip after loading: 292K. Low-water during the session: 204K; largest free block never below 173K.
- **Stack** (not foreseen above).
  - Peak 3.9K on the 68000 build and about 4K on the 030 build. The KS1.3 CLI's default 4000 bytes overflowed.
  - The program now runs on its own 16K stack, allocated once at startup. It is switched in the 1.3 way, with `tc_SPLower`/`tc_SPUpper` under `Forbid`.
  - That stack must be chip RAM on Kickstart 1.x. In fast RAM, KS1.3 corrupted memory (Guru 81000009 at exit on an A500 + 68020 + fast RAM).
- **No dynamic allocation in hot paths.**
  - The program's own `AllocMem` runs once at startup: the pools and the stack.
  - Listing, drawing, sorting, find, the copy loop and both codecs never allocate.
  - System allocations happen only per user action: DOS locks and handles, dialog and progress windows, icon.library on Open, and clipboard.device. GadTools menus are built once at startup on 2.0+.
- **Deflate tradeoff.**
  - Fixed Huffman, 4K blocks, an 8K window, one hash candidate per 3-byte prefix, 16.4K of buffers, with a stored-block fallback.
  - Measured ratios: generated text 40000 → 11250 (28%); the 68000 exe 92K → 66K; already-compressed data +5 bytes per 4K.
  - Speed was not instrumented. At stock 68000, packing 213K from floppy finished within 4 minutes, floppy writes included.
  - Dynamic Huffman or hash chains remain an option if users want tighter archives. They would cost more buffers and CPU time.
- **Second treeview:** still a stretch goal. Nothing measured argues for it on the 512K baseline.

## Provider-neutrality review (task 6.4)

Reviewed 2026-12-21 against the LHA-contract requirement. The review covers every module outside the providers: `fm_ui`, `fm_pane`, `fm_tree`, `fm_ops`, `fm_find`, `fm_clip`, `fm_dialog`, `fm_progress`, `fm_shell`, `fm_assoc` and the registry `fm_provider`. The providers are `fm_amigados`, `fm_doslist`, `fm_zip` and the codecs `fm_inflate`, `fm_deflate` and `fm_crc`.

Method: the include graph, a search for provider symbols, DOS calls and format strings, and a reading of every call into a provider. Only `main.c` includes a provider header; it is the place that registers the providers.

| Area | How it reaches the provider |
|---|---|
| Browsing (pane, tree, find) | Uses `opendir`/`readdir`/`stat` through `fm_provider_for_path`. An archive file appears as a drawer when `fm_provider_browsable` says another provider claims `<file>/`. |
| Computer root | Uses `fm_provider_roots`, backed by each provider's optional `roots` op. |
| Copy in/out, move, delete, rename, new drawer | Goes through `fm_ops`, which calls provider ops only. Moves rename when both paths share a provider, and copy + delete otherwise. Every batch ends with `fm_op_flush` (the provider's `flush`). |
| Attributes | The editor offers the provider's `prot_bits` and writes through `set_prot`. A provider that stores no editable bits gets "not supported here". |
| Clipboard | Stores the provider's name as data only; nothing branches on it. |
| Create / Test Archive | The default name comes from `fm_provider_archive_ext`. A location is created by copying into `<name><ext>/`. `fm_op_test` reads every file so the provider's checks run. |
| Programs, CLI Here, icons | `fm_shell` and `fm_assoc` are system services (dos.library, icon.library). They act only on locations whose provider sets `FM_ATTR_NATIVE`. |

Fixed during the review:
- `fm_shell` compared against `&fm_amigados_ops`. It now checks `FM_ATTR_NATIVE`, and `fm_shell_run` gained the same check.
- The tree and pane called `fm_doslist_volumes` directly. They now use the new `roots` op.
- Create Archive hard-coded ".zip". It now uses the new `archive_ext` field.
- Open inside an archive went to the icon lookup and Open With prompt, which can only fail there. It now reports "copy it out of the archive first".

Accepted by design:
- `main.c` registers the providers.
- The path syntax `Volume:dir/file` is the system's namespace.
- Amiga protection bits are the attribute model (D4).

Interface check: none of the `fm_provider_ops` members requires ZIP or AmigaDOS. The members added since task 1.3 are all generic and optional where a provider cannot support them: `seek`, `flush`, `roots`, `archive_ext` and `FM_ATTR_NATIVE`.

What an LHA provider needs (no UI change):
1. `claims` for `*.lha/` and `*.lzh/` paths.
2. `opendir`/`readdir` that walk the inline headers sequentially, like the ZIP writer walks its local headers.
3. `stat`, and `open`/`read`/`close` with its own decoder in the archive pool.
4. `seek` if it needs one.
5. `FM_ERR_NOTSUP` for the name-level operations it cannot do.
6. `flush` and `archive_ext` only if it creates archives.
7. No `FM_ATTR_NATIVE`.
8. A `fm_provider_register` call in `main.c`.
