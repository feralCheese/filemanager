# Proposal: Amiga File Manager

## Why

Neither the Amiga nor the Atari ST ships a file manager comparable to Windows Explorer, Nemo, or Fileman. The classic tools are awkward for traversing and managing files across volumes, and the popular third-party option (Directory Opus) has a dated, cluttered look. A native Workbench-style file manager would make file management — browsing, copying, moving, archiving — on any Amiga a first-class experience, even on a stock 512K A500.

## What Changes

- New project `amiga/filemanager`: a GUI file manager written in C against the m68k-amiga-elf GCC toolchain, built from the existing three-target Makefile setup (stock A500 68000 → 030/FPU → Vampire V4).
- Runs on a WB1.3-era API baseline (one binary, all Amigas) with runtime detection of Kickstart version and available RAM to unlock extras (richer menus, larger caches, better icons) on 2.x/3.x+ systems.
- File management UI modelled on desktop file managers: a single treeview (computer root → volumes → directories) driving browse panes, icon / list / detail views, multi-select (ctrl+click), clipboard, drag & drop (select-source → choose-destination flow), File menu with keyboard shortcuts and right-click context menus, copy / move / rename / delete / create directory / set+unset attributes, and progress dialogs for all batch operations.
- First-release extras: sorting, a status bar (free space, item count), file-type associations (`.zip` opens in the built-in provider), and streaming search (results stream into the pane; abortable).
- A VFS provider layer designed in from day one so archives appear as browsable locations: AmigaDOS and ZIP providers are live from the first release (create, extract, test, browse); the LHA provider lands in a later phase.
- Native Amiga protection bits (r/w/e/d/p/a/h/s) as the primary attribute model, mapped 1:1 into the common file model; no lossy translation.
- Out of scope for this change: bookmarks/favourites, undo of destructive operations, transparent LHA browsing, a second treeview, and any non-Amiga platform port.

## Capabilities

### New Capabilities
- `filemanager-browsing`: Treeview navigation (computer root → volumes → directories), pane views (icon / list / detail), current-directory handling, sorting, status bar, streaming search.
- `filemanager-operations`: File and directory operations — copy, move, rename, delete, create directory, set/unset protection bits — with progress dialogs, plus input handling (selection, clipboard, drag & drop, menus, shortcuts, context menus).
- `filemanager-providers`: The filesystem-provider abstraction: AmigaDOS provider (volumes via DosList, native protection-bit attributes), ZIP provider (browse/extract/create from day one), and the contract a LHA provider must satisfy in a later phase.

### Modified Capabilities

(none — this introduces a new project; no existing specs change)

## Impact

- New code under `amiga/filemanager/` with its own Makefile following `amiga/README-targets.md` conventions (CPU=68000 default; 030/060 targets).
- Chip-RAM budget on a stock A500: fixed memory pools allocated at startup; all directory/archive walks streamed. No dynamic allocation in hot paths.
- No changes to existing projects; toolchain (GCC 15 m68k-amiga-elf, elf2hunk) and WinUAE debug configs are reused as-is.
- Testing targets: WB1.3 Kickstart (floppy + HDD profiles in WinUAE), later 2.x/3.x and Vampire V4 for enhancement paths.